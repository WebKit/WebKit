//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// EGLExplicitContextTest.cpp:
//   Tests for EGL_ANGLE_explicit_context and the GL_Context* entry points.

#ifdef UNSAFE_BUFFERS_BUILD
#    pragma allow_unsafe_buffers
#endif

#include "libGLESv2/entry_points_gles_context_autogen.h"
#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"
#include "util/EGLWindow.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

using namespace angle;

namespace
{

class EGLExplicitContextTest : public ANGLETest<>
{
  protected:
    EGLExplicitContextTest()
    {
        setWindowWidth(64);
        setWindowHeight(64);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }

    EGLContext createExtraContext(EGLDisplay display)
    {
        EGLConfig config          = getEGLWindow()->getConfig();
        const EGLint attribs[]    = {EGL_CONTEXT_CLIENT_VERSION, getClientMajorVersion(),
                                     EGL_CONTEXT_MINOR_VERSION, getClientMinorVersion(),
                                     EGL_CONTEXT_WEBGL_COMPATIBILITY_ANGLE, EGL_TRUE,
                                     EGL_EXTENSIONS_ENABLED_ANGLE, EGL_TRUE,
                                     EGL_ROBUST_RESOURCE_INITIALIZATION_ANGLE, EGL_TRUE,
                                     EGL_NONE};
        return eglCreateContext(display, config, EGL_NO_CONTEXT, attribs);
    }
};

// Verify eglGetGLContextANGLE validation error cases and pointer stability.
TEST_P(EGLExplicitContextTest, GetGLContextValidationAndStability)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context"));

    // Invalid display -> EGL_BAD_DISPLAY.
    EXPECT_EQ(nullptr, eglGetGLContextANGLE(EGL_NO_DISPLAY, getEGLWindow()->getContext()));
    EXPECT_EGL_ERROR(EGL_BAD_DISPLAY);

    // EGL_NO_CONTEXT and bogus handle -> EGL_BAD_CONTEXT.
    EXPECT_EQ(nullptr, eglGetGLContextANGLE(display, EGL_NO_CONTEXT));
    EXPECT_EGL_ERROR(EGL_BAD_CONTEXT);

    EXPECT_EQ(nullptr, eglGetGLContextANGLE(display, reinterpret_cast<EGLContext>(0x12345678)));
    EXPECT_EGL_ERROR(EGL_BAD_CONTEXT);

    // Context that has never been current -> EGL_BAD_ACCESS.
    EGLContext extraContext = createExtraContext(display);
    ASSERT_NE(extraContext, EGL_NO_CONTEXT);
    EXPECT_EQ(nullptr, eglGetGLContextANGLE(display, extraContext));
    EXPECT_EGL_ERROR(EGL_BAD_ACCESS);

    // Make extraContext current once, verify pointer is non-null and stable even after unbinding.
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, extraContext));

    void *ptr1 = eglGetGLContextANGLE(display, extraContext);
    EXPECT_EGL_SUCCESS();
    EXPECT_NE(nullptr, ptr1);

    void *ptr2 = eglGetGLContextANGLE(display, extraContext);
    EXPECT_EGL_SUCCESS();
    EXPECT_EQ(ptr1, ptr2);

    // Restore test window context; extraContext is no longer current, pointer remains stable.
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
    void *ptr3 = eglGetGLContextANGLE(display, extraContext);
    EXPECT_EGL_SUCCESS();
    EXPECT_EQ(ptr1, ptr3);

    // Context current on another thread -> EGL_BAD_ACCESS.
    {
        std::mutex mutex;
        std::condition_variable cv;
        bool threadMadeCurrent = false;
        bool releaseThread     = false;

        std::thread worker([&]() {
            ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, extraContext));
            {
                std::lock_guard<std::mutex> lock(mutex);
                threadMadeCurrent = true;
            }
            cv.notify_all();

            {
                std::unique_lock<std::mutex> lock(mutex);
                cv.wait(lock, [&]() { return releaseThread; });
            }
            ASSERT_EGL_TRUE(
                eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
        });

        {
            std::unique_lock<std::mutex> lock(mutex);
            cv.wait(lock, [&]() { return threadMadeCurrent; });
        }

        EXPECT_EQ(nullptr, eglGetGLContextANGLE(display, extraContext));
        EXPECT_EGL_ERROR(EGL_BAD_ACCESS);

        {
            std::lock_guard<std::mutex> lock(mutex);
            releaseThread = true;
        }
        cv.notify_all();
        worker.join();
    }

    // Destroyed context -> EGL_BAD_CONTEXT.
    ASSERT_EGL_TRUE(eglDestroyContext(display, extraContext));
    EXPECT_EQ(nullptr, eglGetGLContextANGLE(display, extraContext));
    EXPECT_EGL_ERROR(EGL_BAD_CONTEXT);
}

// Verify GL_Context* functions produce identical state, rendering, and error behavior as the
// implicit-context GL functions on the current context.
TEST_P(EGLExplicitContextTest, ExplicitContextMatchesCurrentContextCalls)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    EGLContext context = getEGLWindow()->getContext();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context"));

    auto glCtx = static_cast<GLcontextANGLE>(eglGetGLContextANGLE(display, context));
    ASSERT_NE(nullptr, glCtx);

    // Private-state mutations & queries interoperate with standard GL calls.
    EXPECT_GL_FALSE(glIsEnabled(GL_BLEND));
    GL_ContextEnable(glCtx, GL_BLEND);
    EXPECT_GL_TRUE(glIsEnabled(GL_BLEND));
    EXPECT_GL_TRUE(GL_ContextIsEnabled(glCtx, GL_BLEND));
    GL_ContextDisable(glCtx, GL_BLEND);
    EXPECT_GL_FALSE(glIsEnabled(GL_BLEND));
    EXPECT_GL_FALSE(GL_ContextIsEnabled(glCtx, GL_BLEND));

    GL_ContextViewport(glCtx, 2, 4, 32, 16);
    GLint viewport[4] = {};
    glGetIntegerv(GL_VIEWPORT, viewport);
    EXPECT_EQ(2, viewport[0]);
    EXPECT_EQ(4, viewport[1]);
    EXPECT_EQ(32, viewport[2]);
    EXPECT_EQ(16, viewport[3]);
    GL_ContextViewport(glCtx, 0, 0, getWindowWidth(), getWindowHeight());

    // Render into an FBO purely through GL_Context* entry points and verify pixels.
    GLuint tex = 0;
    GLuint fbo = 0;
    GL_ContextGenTextures(glCtx, 1, &tex);
    GL_ContextBindTexture(glCtx, GL_TEXTURE_2D, tex);
    GL_ContextTexImage2D(glCtx, GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                         nullptr);
    GL_ContextTexParameteri(glCtx, GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    GL_ContextTexParameteri(glCtx, GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    GL_ContextGenFramebuffers(glCtx, 1, &fbo);
    GL_ContextBindFramebuffer(glCtx, GL_FRAMEBUFFER, fbo);
    GL_ContextFramebufferTexture2D(glCtx, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex,
                                   0);
    ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE,
                     GL_ContextCheckFramebufferStatus(glCtx, GL_FRAMEBUFFER));

    GL_ContextViewport(glCtx, 0, 0, 16, 16);
    GL_ContextClearColor(glCtx, 0.0f, 1.0f, 0.0f, 1.0f);
    GL_ContextClear(glCtx, GL_COLOR_BUFFER_BIT);

    GLColor pixel = GLColor::transparentBlack;
    GL_ContextReadPixels(glCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel);
    EXPECT_EQ(GLColor::green, pixel);

    // Draw a red quad with a shader compiled and linked through GL_Context*.
    const char *vsSource =
        "attribute vec2 a_pos;\n"
        "void main() { gl_Position = vec4(a_pos, 0.0, 1.0); }\n";
    const char *fsSource =
        "precision mediump float;\n"
        "void main() { gl_FragColor = vec4(1.0, 0.0, 0.0, 1.0); }\n";

    GLuint vs = GL_ContextCreateShader(glCtx, GL_VERTEX_SHADER);
    GL_ContextShaderSource(glCtx, vs, 1, &vsSource, nullptr);
    GL_ContextCompileShader(glCtx, vs);
    GLint compiled = 0;
    GL_ContextGetShaderiv(glCtx, vs, GL_COMPILE_STATUS, &compiled);
    ASSERT_NE(0, compiled);

    GLuint fs = GL_ContextCreateShader(glCtx, GL_FRAGMENT_SHADER);
    GL_ContextShaderSource(glCtx, fs, 1, &fsSource, nullptr);
    GL_ContextCompileShader(glCtx, fs);
    GL_ContextGetShaderiv(glCtx, fs, GL_COMPILE_STATUS, &compiled);
    ASSERT_NE(0, compiled);

    GLuint prog = GL_ContextCreateProgram(glCtx);
    GL_ContextAttachShader(glCtx, prog, vs);
    GL_ContextAttachShader(glCtx, prog, fs);
    GL_ContextBindAttribLocation(glCtx, prog, 0, "a_pos");
    GL_ContextLinkProgram(glCtx, prog);
    GLint linked = 0;
    GL_ContextGetProgramiv(glCtx, prog, GL_LINK_STATUS, &linked);
    ASSERT_NE(0, linked);

    const float quadVerts[] = {
        -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f,
    };
    GLuint vbo = 0;
    GL_ContextGenBuffers(glCtx, 1, &vbo);
    GL_ContextBindBuffer(glCtx, GL_ARRAY_BUFFER, vbo);
    GL_ContextBufferData(glCtx, GL_ARRAY_BUFFER, sizeof(quadVerts), quadVerts, GL_STATIC_DRAW);
    GL_ContextUseProgram(glCtx, prog);
    GL_ContextEnableVertexAttribArray(glCtx, 0);
    GL_ContextVertexAttribPointer(glCtx, 0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    GL_ContextDrawArrays(glCtx, GL_TRIANGLE_STRIP, 0, 4);

    pixel = GLColor::transparentBlack;
    GL_ContextReadPixels(glCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel);
    EXPECT_EQ(GLColor::red, pixel);

    // Also check glReadPixels through the normal entry point agrees.
    GLColor normalPixel = GLColor::transparentBlack;
    glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &normalPixel);
    EXPECT_EQ(GLColor::red, normalPixel);

    // Exercise ES3 entry points when on ES3+.
    if (getClientMajorVersion() >= 3)
    {
        GLuint vao = 0;
        GL_ContextGenVertexArrays(glCtx, 1, &vao);
        GL_ContextBindVertexArray(glCtx, vao);
        EXPECT_GL_TRUE(GL_ContextIsVertexArray(glCtx, vao));
        GL_ContextBindVertexArray(glCtx, 0);
        GL_ContextDeleteVertexArrays(glCtx, 1, &vao);

        GLuint sampler = 0;
        GL_ContextGenSamplers(glCtx, 1, &sampler);
        GL_ContextBindSampler(glCtx, 0, sampler);
        GL_ContextSamplerParameteri(glCtx, sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        GLint wrapS = 0;
        GL_ContextGetSamplerParameteriv(glCtx, sampler, GL_TEXTURE_WRAP_S, &wrapS);
        EXPECT_GLENUM_EQ(GL_CLAMP_TO_EDGE, wrapS);
        GL_ContextBindSampler(glCtx, 0, 0);
        GL_ContextDeleteSamplers(glCtx, 1, &sampler);
    }

    // Validation errors through GL_Context* are recorded on the context.
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_ContextGetError(glCtx));
    GL_ContextEnable(glCtx, 0xDEAD);
    EXPECT_GLENUM_EQ(GL_INVALID_ENUM, GL_ContextGetError(glCtx));
    EXPECT_GLENUM_EQ(GL_NO_ERROR, glGetError());

    GL_ContextDeleteBuffers(glCtx, 1, &vbo);
    GL_ContextDeleteProgram(glCtx, prog);
    GL_ContextDeleteShader(glCtx, vs);
    GL_ContextDeleteShader(glCtx, fs);
    GL_ContextBindFramebuffer(glCtx, GL_FRAMEBUFFER, 0);
    GL_ContextDeleteFramebuffers(glCtx, 1, &fbo);
    GL_ContextDeleteTextures(glCtx, 1, &tex);
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_ContextGetError(glCtx));
}

// Verify that when a context is lost, GL_Context* records GL_CONTEXT_LOST on the passed context,
// and commands that accept a lost context continue to work without recording new errors.
TEST_P(EGLExplicitContextTest, ContextLostRecordedOnPassedContext)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    const EGLint attribs[] = {
        EGL_CONTEXT_CLIENT_VERSION,
        getClientMajorVersion(),
        EGL_CONTEXT_MINOR_VERSION,
        getClientMinorVersion(),
        EGL_CONTEXT_OPENGL_RESET_NOTIFICATION_STRATEGY_EXT,
        EGL_LOSE_CONTEXT_ON_RESET_EXT,
        EGL_EXTENSIONS_ENABLED_ANGLE,
        EGL_TRUE,
        EGL_NONE,
    };
    EGLContext extraContext =
        eglCreateContext(display, getEGLWindow()->getConfig(), EGL_NO_CONTEXT, attribs);
    ASSERT_NE(extraContext, EGL_NO_CONTEXT);

    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, extraContext));
    ASSERT_TRUE(IsGLExtensionEnabled("GL_CHROMIUM_lose_context"));
    const bool hasRobustnessKHR      = IsGLExtensionEnabled("GL_KHR_robustness");
    const bool hasParallelShaderComp = IsGLExtensionEnabled("GL_KHR_parallel_shader_compile");

    auto glCtx = static_cast<GLcontextANGLE>(eglGetGLContextANGLE(display, extraContext));
    ASSERT_NE(nullptr, glCtx);

    GLuint shader = GL_ContextCreateShader(glCtx, GL_VERTEX_SHADER);
    ASSERT_NE(0u, shader);

    GL_ContextLoseContextCHROMIUM(glCtx, GL_GUILTY_CONTEXT_RESET_EXT,
                                  GL_INNOCENT_CONTEXT_RESET_EXT);
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_ContextGetError(glCtx));

    // Commands that do not accept a lost context record GL_CONTEXT_LOST on glCtx and return
    // default values.
    GL_ContextEnable(glCtx, GL_BLEND);
    EXPECT_GLENUM_EQ(GL_CONTEXT_LOST, GL_ContextGetError(glCtx));
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_ContextGetError(glCtx));

    EXPECT_EQ(0u, GL_ContextCreateProgram(glCtx));
    EXPECT_GLENUM_EQ(GL_CONTEXT_LOST, GL_ContextGetError(glCtx));

    // Polling queries that accept a lost context return completion/reset status as expected.
    if (hasParallelShaderComp)
    {
        GLint completionStatus = 0;
        GL_ContextGetShaderiv(glCtx, shader, GL_COMPLETION_STATUS_KHR, &completionStatus);
        EXPECT_GLENUM_EQ(GL_CONTEXT_LOST, GL_ContextGetError(glCtx));
        EXPECT_GLENUM_EQ(GL_TRUE, completionStatus);
    }

    GLint shaderType = 0xBADF00D;
    GL_ContextGetShaderiv(glCtx, shader, GL_SHADER_TYPE, &shaderType);
    EXPECT_GLENUM_EQ(GL_CONTEXT_LOST, GL_ContextGetError(glCtx));
    EXPECT_EQ(0xBADF00D, shaderType);

    if (hasRobustnessKHR)
    {
        EXPECT_GLENUM_EQ(GL_GUILTY_CONTEXT_RESET_KHR, GL_ContextGetGraphicsResetStatusKHR(glCtx));
        EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_ContextGetError(glCtx));
    }

    ASSERT_TRUE(getEGLWindow()->makeCurrent());
    ASSERT_EGL_TRUE(eglDestroyContext(display, extraContext));
}

// Verify that with a context not current, framebuffer 0 remains registered (reporting
// GL_FRAMEBUFFER_UNDEFINED_OES / GL_INVALID_FRAMEBUFFER_OPERATION), including after deleting a
// bound user framebuffer.
TEST_P(EGLExplicitContextTest, NonCurrentDefaultFramebufferAndDeleteBoundFramebuffer)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    EGLContext contextB = createExtraContext(display);
    ASSERT_NE(contextB, EGL_NO_CONTEXT);
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contextB));
    auto glCtxB = static_cast<GLcontextANGLE>(eglGetGLContextANGLE(display, contextB));
    ASSERT_NE(nullptr, glCtxB);

    // Switch back to the window's context so contextB is no longer current.
    ASSERT_TRUE(getEGLWindow()->makeCurrent());

    // Framebuffer 0 is bound on contextB with no surface: draws/clears/reads fail with
    // GL_INVALID_FRAMEBUFFER_OPERATION instead of dereferencing null.
    EXPECT_GLENUM_EQ(GL_FRAMEBUFFER_UNDEFINED_OES,
                     GL_ContextCheckFramebufferStatus(glCtxB, GL_FRAMEBUFFER));
    GL_ContextClear(glCtxB, GL_COLOR_BUFFER_BIT);
    EXPECT_GLENUM_EQ(GL_INVALID_FRAMEBUFFER_OPERATION, GL_ContextGetError(glCtxB));

    GLColor pixel = GLColor::transparentBlack;
    GL_ContextReadPixels(glCtxB, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel);
    EXPECT_GLENUM_EQ(GL_INVALID_FRAMEBUFFER_OPERATION, GL_ContextGetError(glCtxB));

    // Create, bind, use, and then delete a scratch FBO while contextB is not current; deleting the
    // bound FBO rebinds framebuffer 0, which must remain valid and report incomplete.
    GLuint tex = 0;
    GLuint fbo = 0;
    GL_ContextGenTextures(glCtxB, 1, &tex);
    GL_ContextBindTexture(glCtxB, GL_TEXTURE_2D, tex);
    // Robust resource initialization uses a zero-filled scratch buffer while not current.
    GL_ContextTexImage2D(glCtxB, GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                         nullptr);
    GL_ContextGenFramebuffers(glCtxB, 1, &fbo);
    GL_ContextBindFramebuffer(glCtxB, GL_FRAMEBUFFER, fbo);
    GL_ContextFramebufferTexture2D(glCtxB, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex,
                                   0);
    ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE,
                     GL_ContextCheckFramebufferStatus(glCtxB, GL_FRAMEBUFFER));

    GL_ContextClearColor(glCtxB, 0.0f, 0.0f, 1.0f, 1.0f);
    GL_ContextClear(glCtxB, GL_COLOR_BUFFER_BIT);
    GL_ContextFlush(glCtxB);
    GL_ContextFinish(glCtxB);
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_ContextGetError(glCtxB));

    // Delete the bound FBO without rebinding 0 first.
    GL_ContextDeleteFramebuffers(glCtxB, 1, &fbo);
    GL_ContextDeleteTextures(glCtxB, 1, &tex);
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_ContextGetError(glCtxB));

    GLint drawFbo = -1;
    GL_ContextGetIntegerv(glCtxB, GL_FRAMEBUFFER_BINDING, &drawFbo);
    EXPECT_EQ(0, drawFbo);
    EXPECT_GLENUM_EQ(GL_FRAMEBUFFER_UNDEFINED_OES,
                     GL_ContextCheckFramebufferStatus(glCtxB, GL_FRAMEBUFFER));
    GL_ContextClear(glCtxB, GL_COLOR_BUFFER_BIT);
    EXPECT_GLENUM_EQ(GL_INVALID_FRAMEBUFFER_OPERATION, GL_ContextGetError(glCtxB));

    ASSERT_EGL_TRUE(eglDestroyContext(display, contextB));
}

// Verify that losing a non-current context B does not clear the thread's current context A or
// disrupt normal GL calls on A.
TEST_P(EGLExplicitContextTest, NonCurrentContextLossDoesNotAffectCurrentContext)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    const EGLint attribs[] = {
        EGL_CONTEXT_CLIENT_VERSION,
        getClientMajorVersion(),
        EGL_CONTEXT_MINOR_VERSION,
        getClientMinorVersion(),
        EGL_CONTEXT_OPENGL_RESET_NOTIFICATION_STRATEGY_EXT,
        EGL_LOSE_CONTEXT_ON_RESET_EXT,
        EGL_EXTENSIONS_ENABLED_ANGLE,
        EGL_TRUE,
        EGL_NONE,
    };
    EGLContext contextB =
        eglCreateContext(display, getEGLWindow()->getConfig(), EGL_NO_CONTEXT, attribs);
    ASSERT_NE(contextB, EGL_NO_CONTEXT);
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contextB));
    ASSERT_TRUE(IsGLExtensionEnabled("GL_CHROMIUM_lose_context"));
    auto glCtxB = static_cast<GLcontextANGLE>(eglGetGLContextANGLE(display, contextB));
    ASSERT_NE(nullptr, glCtxB);

    // Make context A (the window context) current.
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ASSERT_GL_NO_ERROR();

    // Lose context B while context A is current on this thread.
    GL_ContextLoseContextCHROMIUM(glCtxB, GL_GUILTY_CONTEXT_RESET_EXT,
                                  GL_INNOCENT_CONTEXT_RESET_EXT);
    GL_ContextEnable(glCtxB, GL_BLEND);
    EXPECT_GLENUM_EQ(GL_CONTEXT_LOST, GL_ContextGetError(glCtxB));

    // Normal implicit-context GL calls on context A must continue working without error.
    glEnable(GL_BLEND);
    EXPECT_GL_TRUE(glIsEnabled(GL_BLEND));
    glDisable(GL_BLEND);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    EXPECT_GL_NO_ERROR();

    ASSERT_EGL_TRUE(eglDestroyContext(display, contextB));
}

// Verify destroying a context that was used while not current (both when another context is
// current and when EGL_NO_CONTEXT is current).
TEST_P(EGLExplicitContextTest, DestroyNonCurrentContext)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    for (int i = 0; i < 2; ++i)
    {
        EGLContext contextB = createExtraContext(display);
        ASSERT_NE(contextB, EGL_NO_CONTEXT);
        ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contextB));
        auto glCtxB = static_cast<GLcontextANGLE>(eglGetGLContextANGLE(display, contextB));
        ASSERT_NE(nullptr, glCtxB);

        if (i == 0)
        {
            ASSERT_TRUE(getEGLWindow()->makeCurrent());
        }
        else
        {
            ASSERT_EGL_TRUE(
                eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
        }

        GLuint tex = 0;
        GLuint fbo = 0;
        GL_ContextGenTextures(glCtxB, 1, &tex);
        GL_ContextBindTexture(glCtxB, GL_TEXTURE_2D, tex);
        GL_ContextTexImage2D(glCtxB, GL_TEXTURE_2D, 0, GL_RGBA, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                             nullptr);
        GL_ContextGenFramebuffers(glCtxB, 1, &fbo);
        GL_ContextBindFramebuffer(glCtxB, GL_FRAMEBUFFER, fbo);
        GL_ContextFramebufferTexture2D(glCtxB, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                       tex, 0);
        GL_ContextClearColor(glCtxB, 1.0f, 0.0f, 0.0f, 1.0f);
        GL_ContextClear(glCtxB, GL_COLOR_BUFFER_BIT);
        GL_ContextFinish(glCtxB);
        EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_ContextGetError(glCtxB));

        ASSERT_EGL_TRUE(eglDestroyContext(display, contextB));
    }

    ASSERT_TRUE(getEGLWindow()->makeCurrent());
}

// Helper holding a non-current explicit context with a color FBO and a simple quad program.
struct OffscreenExplicitContext
{
    EGLDisplay display   = EGL_NO_DISPLAY;
    EGLContext eglCtx    = EGL_NO_CONTEXT;
    GLcontextANGLE glCtx = nullptr;
    GLuint tex           = 0;
    GLuint fbo           = 0;
    GLuint vs            = 0;
    GLuint fs            = 0;
    GLuint program       = 0;
    GLint colorLoc       = -1;

    void init(EGLDisplay dpy, EGLConfig config, EGLint majorVersion, EGLint minorVersion)
    {
        display                = dpy;
        const EGLint attribs[] = {
            EGL_CONTEXT_CLIENT_VERSION,
            majorVersion,
            EGL_CONTEXT_MINOR_VERSION,
            minorVersion,
            EGL_EXTENSIONS_ENABLED_ANGLE,
            EGL_TRUE,
            EGL_NONE,
        };
        eglCtx = eglCreateContext(display, config, EGL_NO_CONTEXT, attribs);
        ASSERT_NE(eglCtx, EGL_NO_CONTEXT);
        ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, eglCtx));
        glCtx = static_cast<GLcontextANGLE>(eglGetGLContextANGLE(display, eglCtx));
        ASSERT_NE(nullptr, glCtx);

        GL_ContextGenTextures(glCtx, 1, &tex);
        GL_ContextBindTexture(glCtx, GL_TEXTURE_2D, tex);
        GL_ContextTexImage2D(glCtx, GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA,
                             GL_UNSIGNED_BYTE, nullptr);
        GL_ContextTexParameteri(glCtx, GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        GL_ContextTexParameteri(glCtx, GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

        GL_ContextGenFramebuffers(glCtx, 1, &fbo);
        GL_ContextBindFramebuffer(glCtx, GL_FRAMEBUFFER, fbo);
        GL_ContextFramebufferTexture2D(glCtx, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                       tex, 0);
        ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE,
                         GL_ContextCheckFramebufferStatus(glCtx, GL_FRAMEBUFFER));
        GL_ContextViewport(glCtx, 0, 0, 16, 16);

        const char *vsSrc =
            "attribute vec2 a_pos;\n"
            "void main() { gl_Position = vec4(a_pos, 0.0, 1.0); }\n";
        const char *fsSrc =
            "precision mediump float;\n"
            "uniform vec4 u_color;\n"
            "void main() { gl_FragColor = u_color; }\n";

        vs = GL_ContextCreateShader(glCtx, GL_VERTEX_SHADER);
        GL_ContextShaderSource(glCtx, vs, 1, &vsSrc, nullptr);
        GL_ContextCompileShader(glCtx, vs);
        fs = GL_ContextCreateShader(glCtx, GL_FRAGMENT_SHADER);
        GL_ContextShaderSource(glCtx, fs, 1, &fsSrc, nullptr);
        GL_ContextCompileShader(glCtx, fs);
        program = GL_ContextCreateProgram(glCtx);
        GL_ContextAttachShader(glCtx, program, vs);
        GL_ContextAttachShader(glCtx, program, fs);
        GL_ContextBindAttribLocation(glCtx, program, 0, "a_pos");
        GL_ContextLinkProgram(glCtx, program);
        GLint linked = 0;
        GL_ContextGetProgramiv(glCtx, program, GL_LINK_STATUS, &linked);
        ASSERT_NE(0, linked);
        colorLoc = GL_ContextGetUniformLocation(glCtx, program, "u_color");
        ASSERT_NE(-1, colorLoc);
        GL_ContextUseProgram(glCtx, program);
    }

    void destroy()
    {
        if (glCtx != nullptr)
        {
            GL_ContextDeleteProgram(glCtx, program);
            GL_ContextDeleteShader(glCtx, vs);
            GL_ContextDeleteShader(glCtx, fs);
            GL_ContextDeleteFramebuffers(glCtx, 1, &fbo);
            GL_ContextDeleteTextures(glCtx, 1, &tex);
            glCtx = nullptr;
        }
        if (eglCtx != EGL_NO_CONTEXT && display != EGL_NO_DISPLAY)
        {
            ASSERT_EGL_TRUE(eglDestroyContext(display, eglCtx));
            eglCtx = EGL_NO_CONTEXT;
        }
    }

    ~OffscreenExplicitContext() { destroy(); }
};

// A draws without flush, then B draws and reads back. Without serial command-buffer commit ordering
// on Metal, B's readback waits on A's uncommitted front command buffer and hangs.
TEST_P(EGLExplicitContextTest, UnflushedDrawOnContextAThenDrawAndReadbackOnContextB)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context_not_current"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    OffscreenExplicitContext ctxA;
    OffscreenExplicitContext ctxB;
    ASSERT_NO_FATAL_FAILURE(
        ctxA.init(display, getEGLWindow()->getConfig(), getClientMajorVersion(),
                  getClientMinorVersion()));
    ASSERT_NO_FATAL_FAILURE(
        ctxB.init(display, getEGLWindow()->getConfig(), getClientMajorVersion(),
                  getClientMinorVersion()));
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));

    const float quad[] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};
    GLuint vboA        = 0;
    GLuint vboB        = 0;
    GL_ContextGenBuffers(ctxA.glCtx, 1, &vboA);
    GL_ContextBindBuffer(ctxA.glCtx, GL_ARRAY_BUFFER, vboA);
    GL_ContextBufferData(ctxA.glCtx, GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    GL_ContextEnableVertexAttribArray(ctxA.glCtx, 0);
    GL_ContextVertexAttribPointer(ctxA.glCtx, 0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    GL_ContextGenBuffers(ctxB.glCtx, 1, &vboB);
    GL_ContextBindBuffer(ctxB.glCtx, GL_ARRAY_BUFFER, vboB);
    GL_ContextBufferData(ctxB.glCtx, GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    GL_ContextEnableVertexAttribArray(ctxB.glCtx, 0);
    GL_ContextVertexAttribPointer(ctxB.glCtx, 0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    // Flush setup work so both contexts start with no open command buffer.
    GL_ContextFinish(ctxA.glCtx);
    GL_ContextFinish(ctxB.glCtx);

    // Context A draws red WITHOUT flushing.
    GL_ContextUniform4f(ctxA.glCtx, ctxA.colorLoc, 1.0f, 0.0f, 0.0f, 1.0f);
    GL_ContextDrawArrays(ctxA.glCtx, GL_TRIANGLE_STRIP, 0, 4);

    // Context B draws green and reads back immediately (no eglMakeCurrent, no flush on A).
    GL_ContextUniform4f(ctxB.glCtx, ctxB.colorLoc, 0.0f, 1.0f, 0.0f, 1.0f);
    GL_ContextDrawArrays(ctxB.glCtx, GL_TRIANGLE_STRIP, 0, 4);

    GLColor pixelB = GLColor::transparentBlack;
    GL_ContextReadPixels(ctxB.glCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixelB);
    EXPECT_EQ(GLColor::green, pixelB);

    GLColor pixelA = GLColor::transparentBlack;
    GL_ContextReadPixels(ctxA.glCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixelA);
    EXPECT_EQ(GLColor::red, pixelA);

    GL_ContextDeleteBuffers(ctxA.glCtx, 1, &vboA);
    GL_ContextDeleteBuffers(ctxB.glCtx, 1, &vboB);
    ctxA.destroy();
    ctxB.destroy();
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
}

// A's fence is signaled after B draws and calls glFinish.
TEST_P(EGLExplicitContextTest, FenceOnContextASignaledAfterContextBFinish)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3);

    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context_not_current"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    OffscreenExplicitContext ctxA;
    OffscreenExplicitContext ctxB;
    ASSERT_NO_FATAL_FAILURE(
        ctxA.init(display, getEGLWindow()->getConfig(), getClientMajorVersion(),
                  getClientMinorVersion()));
    ASSERT_NO_FATAL_FAILURE(
        ctxB.init(display, getEGLWindow()->getConfig(), getClientMajorVersion(),
                  getClientMinorVersion()));
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));

    GL_ContextFinish(ctxA.glCtx);
    GL_ContextFinish(ctxB.glCtx);

    // Context A clears and inserts a GL fence sync without flushing.
    GL_ContextClearColor(ctxA.glCtx, 1.0f, 0.0f, 0.0f, 1.0f);
    GL_ContextClear(ctxA.glCtx, GL_COLOR_BUFFER_BIT);
    GLsync syncA = GL_ContextFenceSync(ctxA.glCtx, GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    ASSERT_NE(nullptr, syncA);

    // Context B clears and calls glFinish; starting B's command buffer commits A's buffer first.
    GL_ContextClearColor(ctxB.glCtx, 0.0f, 1.0f, 0.0f, 1.0f);
    GL_ContextClear(ctxB.glCtx, GL_COLOR_BUFFER_BIT);
    GL_ContextFinish(ctxB.glCtx);

    GLint status = GL_UNSIGNALED;
    GL_ContextGetSynciv(ctxA.glCtx, syncA, GL_SYNC_STATUS, 1, nullptr, &status);
    EXPECT_GLENUM_EQ(GL_SIGNALED, status);
    EXPECT_GLENUM_EQ(GL_ALREADY_SIGNALED, GL_ContextClientWaitSync(ctxA.glCtx, syncA, 0, 0));

    GL_ContextDeleteSync(ctxA.glCtx, syncA);
    ctxA.destroy();
    ctxB.destroy();
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
}

// A reuses one vertex buffer across an interleaved B draw+finish, and A's earlier draw output is
// not overwritten by the subsequent BufferSubData update.
TEST_P(EGLExplicitContextTest, BufferReuseOnContextAWhileContextBFinishes)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context_not_current"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    OffscreenExplicitContext ctxA;
    OffscreenExplicitContext ctxB;
    ASSERT_NO_FATAL_FAILURE(
        ctxA.init(display, getEGLWindow()->getConfig(), getClientMajorVersion(),
                  getClientMinorVersion()));
    ASSERT_NO_FATAL_FAILURE(
        ctxB.init(display, getEGLWindow()->getConfig(), getClientMajorVersion(),
                  getClientMinorVersion()));
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));

    // Program on A reading per-vertex position + color from one VBO.
    const char *vsColor =
        "attribute vec2 a_pos;\n"
        "attribute vec4 a_color;\n"
        "varying vec4 v_color;\n"
        "void main() { v_color = a_color; gl_Position = vec4(a_pos, 0.0, 1.0); }\n";
    const char *fsColor =
        "precision mediump float;\n"
        "varying vec4 v_color;\n"
        "void main() { gl_FragColor = v_color; }\n";

    GLuint vs   = GL_ContextCreateShader(ctxA.glCtx, GL_VERTEX_SHADER);
    GLuint fs   = GL_ContextCreateShader(ctxA.glCtx, GL_FRAGMENT_SHADER);
    GLuint prog = GL_ContextCreateProgram(ctxA.glCtx);
    GL_ContextShaderSource(ctxA.glCtx, vs, 1, &vsColor, nullptr);
    GL_ContextCompileShader(ctxA.glCtx, vs);
    GL_ContextShaderSource(ctxA.glCtx, fs, 1, &fsColor, nullptr);
    GL_ContextCompileShader(ctxA.glCtx, fs);
    GL_ContextAttachShader(ctxA.glCtx, prog, vs);
    GL_ContextAttachShader(ctxA.glCtx, prog, fs);
    GL_ContextBindAttribLocation(ctxA.glCtx, prog, 0, "a_pos");
    GL_ContextBindAttribLocation(ctxA.glCtx, prog, 1, "a_color");
    GL_ContextLinkProgram(ctxA.glCtx, prog);
    GL_ContextUseProgram(ctxA.glCtx, prog);

    struct Vertex
    {
        float x, y;
        float r, g, b, a;
    };
    const Vertex leftRed[4] = {
        {-1.0f, -1.0f, 1.0f, 0.0f, 0.0f, 1.0f},
        {0.0f, -1.0f, 1.0f, 0.0f, 0.0f, 1.0f},
        {-1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f},
        {0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f},
    };
    const Vertex rightGreen[4] = {
        {0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 1.0f},
        {1.0f, -1.0f, 0.0f, 1.0f, 0.0f, 1.0f},
        {0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f},
        {1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f},
    };

    GLuint vbo = 0;
    GL_ContextGenBuffers(ctxA.glCtx, 1, &vbo);
    GL_ContextBindBuffer(ctxA.glCtx, GL_ARRAY_BUFFER, vbo);
    GL_ContextBufferData(ctxA.glCtx, GL_ARRAY_BUFFER, sizeof(leftRed), leftRed, GL_DYNAMIC_DRAW);
    GL_ContextEnableVertexAttribArray(ctxA.glCtx, 0);
    GL_ContextEnableVertexAttribArray(ctxA.glCtx, 1);
    GL_ContextVertexAttribPointer(ctxA.glCtx, 0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    GL_ContextVertexAttribPointer(ctxA.glCtx, 1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                                  reinterpret_cast<const void *>(2 * sizeof(float)));

    GL_ContextClearColor(ctxA.glCtx, 0.0f, 0.0f, 0.0f, 1.0f);
    GL_ContextClear(ctxA.glCtx, GL_COLOR_BUFFER_BIT);
    GL_ContextFinish(ctxA.glCtx);
    GL_ContextFinish(ctxB.glCtx);

    // Draw left half red on A without flushing.
    GL_ContextDrawArrays(ctxA.glCtx, GL_TRIANGLE_STRIP, 0, 4);

    // B clears and finishes.
    GL_ContextClearColor(ctxB.glCtx, 0.0f, 0.0f, 1.0f, 1.0f);
    GL_ContextClear(ctxB.glCtx, GL_COLOR_BUFFER_BIT);
    GL_ContextFinish(ctxB.glCtx);

    // Update the same VBO on A to draw the right half green.
    GL_ContextBufferSubData(ctxA.glCtx, GL_ARRAY_BUFFER, 0, sizeof(rightGreen), rightGreen);
    GL_ContextDrawArrays(ctxA.glCtx, GL_TRIANGLE_STRIP, 0, 4);

    GLColor leftPixel  = GLColor::transparentBlack;
    GLColor rightPixel = GLColor::transparentBlack;
    GL_ContextReadPixels(ctxA.glCtx, 4, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &leftPixel);
    GL_ContextReadPixels(ctxA.glCtx, 12, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &rightPixel);
    EXPECT_EQ(GLColor::red, leftPixel);
    EXPECT_EQ(GLColor::green, rightPixel);

    GL_ContextDeleteBuffers(ctxA.glCtx, 1, &vbo);
    GL_ContextDeleteProgram(ctxA.glCtx, prog);
    GL_ContextDeleteShader(ctxA.glCtx, vs);
    GL_ContextDeleteShader(ctxA.glCtx, fs);
    ctxA.destroy();
    ctxB.destroy();
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
}

// Destroying a non-current context that currently holds an open (uncommitted) command buffer clears
// DisplayMtl's last-recording-context pointer so subsequent contexts work safely.
TEST_P(EGLExplicitContextTest, DestroyContextWithOpenCommandBuffer)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context_not_current"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    OffscreenExplicitContext ctxA;
    OffscreenExplicitContext ctxB;
    ASSERT_NO_FATAL_FAILURE(
        ctxA.init(display, getEGLWindow()->getConfig(), getClientMajorVersion(),
                  getClientMinorVersion()));
    ASSERT_NO_FATAL_FAILURE(
        ctxB.init(display, getEGLWindow()->getConfig(), getClientMajorVersion(),
                  getClientMinorVersion()));
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));

    GL_ContextFinish(ctxA.glCtx);
    GL_ContextFinish(ctxB.glCtx);

    // Leave ctxA with an open uncommitted command buffer and immediately destroy its EGLContext.
    GL_ContextClearColor(ctxA.glCtx, 1.0f, 0.0f, 0.0f, 1.0f);
    GL_ContextClear(ctxA.glCtx, GL_COLOR_BUFFER_BIT);
    ctxA.glCtx = nullptr;
    ASSERT_EGL_TRUE(eglDestroyContext(display, ctxA.eglCtx));
    ctxA.eglCtx = EGL_NO_CONTEXT;

    // Now record and read back on ctxB; must not touch the destroyed ctxA pointer.
    GL_ContextClearColor(ctxB.glCtx, 0.0f, 1.0f, 0.0f, 1.0f);
    GL_ContextClear(ctxB.glCtx, GL_COLOR_BUFFER_BIT);
    GLColor pixelB = GLColor::transparentBlack;
    GL_ContextReadPixels(ctxB.glCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixelB);
    EXPECT_EQ(GLColor::green, pixelB);

    ctxB.destroy();
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
}

// Verify eglWaitUntilWorkScheduledANGLE schedules work recorded across multiple non-current
// contexts.
TEST_P(EGLExplicitContextTest, WaitUntilWorkScheduledWithMultipleContexts)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ANGLE_SKIP_TEST_IF(
        !IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_wait_until_work_scheduled"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_explicit_context_not_current"));
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    OffscreenExplicitContext ctxA;
    OffscreenExplicitContext ctxB;
    ASSERT_NO_FATAL_FAILURE(
        ctxA.init(display, getEGLWindow()->getConfig(), getClientMajorVersion(),
                  getClientMinorVersion()));
    ASSERT_NO_FATAL_FAILURE(
        ctxB.init(display, getEGLWindow()->getConfig(), getClientMajorVersion(),
                  getClientMinorVersion()));
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));

    GL_ContextClearColor(ctxA.glCtx, 1.0f, 0.0f, 0.0f, 1.0f);
    GL_ContextClear(ctxA.glCtx, GL_COLOR_BUFFER_BIT);

    GL_ContextClearColor(ctxB.glCtx, 0.0f, 0.0f, 1.0f, 1.0f);
    GL_ContextClear(ctxB.glCtx, GL_COLOR_BUFFER_BIT);

    eglWaitUntilWorkScheduledANGLE(display);
    EXPECT_EGL_SUCCESS();

    GLColor pixelA = GLColor::transparentBlack;
    GLColor pixelB = GLColor::transparentBlack;
    GL_ContextReadPixels(ctxA.glCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixelA);
    GL_ContextReadPixels(ctxB.glCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixelB);
    EXPECT_EQ(GLColor::red, pixelA);
    EXPECT_EQ(GLColor::blue, pixelB);

    ctxA.destroy();
    ctxB.destroy();
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
}

class EGLExplicitContextUninitializedDisplayTest : public ANGLETest<>
{};

TEST_P(EGLExplicitContextUninitializedDisplayTest, NeedsInitializedDisplay)
{
    EXPECT_EQ(nullptr, eglGetGLContextANGLE(EGL_NO_DISPLAY, EGL_NO_CONTEXT));
    EXPECT_EGL_ERROR(EGL_BAD_DISPLAY);

    const EGLAttrib displayAttributes[] = {EGL_PLATFORM_ANGLE_TYPE_ANGLE, GetParam().getRenderer(),
                                           EGL_NONE};
    EGLDisplay display                  = eglGetPlatformDisplay(
        EGL_PLATFORM_ANGLE_ANGLE, reinterpret_cast<void *>(EGL_DEFAULT_DISPLAY), displayAttributes);
    ASSERT_NE(display, EGL_NO_DISPLAY);
    EXPECT_EQ(nullptr, eglGetGLContextANGLE(display, EGL_NO_CONTEXT));
    EXPECT_EGL_ERROR(EGL_NOT_INITIALIZED);
}

}  // anonymous namespace

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLExplicitContextTest);
ANGLE_INSTANTIATE_TEST(EGLExplicitContextTest,
                       ES2_METAL(),
                       ES3_METAL(),
                       ES2_WEBGPU(),
                       ES3_WEBGPU());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLExplicitContextUninitializedDisplayTest);
ANGLE_INSTANTIATE_TEST(EGLExplicitContextUninitializedDisplayTest,
                       WithNoFixture(ES2_METAL()),
                       WithNoFixture(ES3_METAL()),
                       WithNoFixture(ES2_WEBGPU()),
                       WithNoFixture(ES3_WEBGPU()));
