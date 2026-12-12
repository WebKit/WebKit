//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// EGLExplicitContextTest.cpp:
//   Tests for GL_ANGLE_explicit_context entry points.

#ifdef UNSAFE_BUFFERS_BUILD
#    pragma allow_unsafe_buffers
#endif

#include "libGLESv2/entry_points_gles_ext_explicit_context_autogen.h"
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
        EGLConfig config       = getEGLWindow()->getConfig();
        const EGLint attribs[] = {EGL_CONTEXT_CLIENT_VERSION,
                                  getClientMajorVersion(),
                                  EGL_CONTEXT_MINOR_VERSION,
                                  getClientMinorVersion(),
                                  EGL_CONTEXT_WEBGL_COMPATIBILITY_ANGLE,
                                  EGL_TRUE,
                                  EGL_EXTENSIONS_ENABLED_ANGLE,
                                  EGL_TRUE,
                                  EGL_ROBUST_RESOURCE_INITIALIZATION_ANGLE,
                                  EGL_TRUE,
                                  EGL_NONE};
        return eglCreateContext(display, config, EGL_NO_CONTEXT, attribs);
    }
};

// Verify GL_ANGLE_explicit_context is advertised and eglGetProcAddress resolves gl*ContextANGLE
// entry points to the corresponding GL_*ContextANGLE functions.
TEST_P(EGLExplicitContextTest, ExtensionAndGetProcAddress)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    EGLContext context = getEGLWindow()->getContext();

    ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_explicit_context"));

    using PFNGLENABLECONTEXTANGLEPROC =
        void(GL_APIENTRYP)(GLeglDisplayANGLE, GLeglContextANGLE, GLenum);
    using PFNGLISENABLEDCONTEXTANGLEPROC =
        GLboolean(GL_APIENTRYP)(GLeglDisplayANGLE, GLeglContextANGLE, GLenum);
    using PFNGLDISABLECONTEXTANGLEPROC =
        void(GL_APIENTRYP)(GLeglDisplayANGLE, GLeglContextANGLE, GLenum);
    using PFNGLGETERRORCONTEXTANGLEPROC =
        GLenum(GL_APIENTRYP)(GLeglDisplayANGLE, GLeglContextANGLE);

    auto pfnEnable =
        reinterpret_cast<PFNGLENABLECONTEXTANGLEPROC>(eglGetProcAddress("glEnableContextANGLE"));
    auto pfnIsEnabled = reinterpret_cast<PFNGLISENABLEDCONTEXTANGLEPROC>(
        eglGetProcAddress("glIsEnabledContextANGLE"));
    auto pfnDisable =
        reinterpret_cast<PFNGLDISABLECONTEXTANGLEPROC>(eglGetProcAddress("glDisableContextANGLE"));
    auto pfnGetError = reinterpret_cast<PFNGLGETERRORCONTEXTANGLEPROC>(
        eglGetProcAddress("glGetErrorContextANGLE"));

    ASSERT_NE(nullptr, pfnEnable);
    ASSERT_NE(nullptr, pfnIsEnabled);
    ASSERT_NE(nullptr, pfnDisable);
    ASSERT_NE(nullptr, pfnGetError);

    EXPECT_EQ(&GL_EnableContextANGLE, pfnEnable);
    EXPECT_EQ(&GL_IsEnabledContextANGLE, pfnIsEnabled);
    EXPECT_EQ(&GL_DisableContextANGLE, pfnDisable);
    EXPECT_EQ(&GL_GetErrorContextANGLE, pfnGetError);

    EXPECT_GL_FALSE(pfnIsEnabled(display, context, GL_BLEND));
    pfnEnable(display, context, GL_BLEND);
    EXPECT_GL_TRUE(glIsEnabled(GL_BLEND));
    EXPECT_GL_TRUE(pfnIsEnabled(display, context, GL_BLEND));
    pfnDisable(display, context, GL_BLEND);
    EXPECT_GL_FALSE(glIsEnabled(GL_BLEND));
    EXPECT_GLENUM_EQ(GL_NO_ERROR, pfnGetError(display, context));
}

// Verify GL_*ContextANGLE functions produce identical state, rendering, and error behavior as the
// implicit-context GL functions on the current context.
TEST_P(EGLExplicitContextTest, ExplicitContextMatchesCurrentContextCalls)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    EGLContext context = getEGLWindow()->getContext();
    ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_explicit_context"));

    // Private-state mutations & queries interoperate with standard GL calls.
    EXPECT_GL_FALSE(glIsEnabled(GL_BLEND));
    GL_EnableContextANGLE(display, context, GL_BLEND);
    EXPECT_GL_TRUE(glIsEnabled(GL_BLEND));
    EXPECT_GL_TRUE(GL_IsEnabledContextANGLE(display, context, GL_BLEND));
    GL_DisableContextANGLE(display, context, GL_BLEND);
    EXPECT_GL_FALSE(glIsEnabled(GL_BLEND));
    EXPECT_GL_FALSE(GL_IsEnabledContextANGLE(display, context, GL_BLEND));

    GL_ViewportContextANGLE(display, context, 2, 4, 32, 16);
    GLint viewport[4] = {};
    glGetIntegerv(GL_VIEWPORT, viewport);
    EXPECT_EQ(2, viewport[0]);
    EXPECT_EQ(4, viewport[1]);
    EXPECT_EQ(32, viewport[2]);
    EXPECT_EQ(16, viewport[3]);
    GL_ViewportContextANGLE(display, context, 0, 0, getWindowWidth(), getWindowHeight());

    // Render into an FBO purely through GL_*ContextANGLE entry points and verify pixels.
    GLuint tex = 0;
    GLuint fbo = 0;
    GL_GenTexturesContextANGLE(display, context, 1, &tex);
    GL_BindTextureContextANGLE(display, context, GL_TEXTURE_2D, tex);
    GL_TexImage2DContextANGLE(display, context, GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA,
                              GL_UNSIGNED_BYTE, nullptr);
    GL_TexParameteriContextANGLE(display, context, GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                                 GL_NEAREST);
    GL_TexParameteriContextANGLE(display, context, GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
                                 GL_NEAREST);

    GL_GenFramebuffersContextANGLE(display, context, 1, &fbo);
    GL_BindFramebufferContextANGLE(display, context, GL_FRAMEBUFFER, fbo);
    GL_FramebufferTexture2DContextANGLE(display, context, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                        GL_TEXTURE_2D, tex, 0);
    ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE,
                     GL_CheckFramebufferStatusContextANGLE(display, context, GL_FRAMEBUFFER));

    GL_ViewportContextANGLE(display, context, 0, 0, 16, 16);
    GL_ClearColorContextANGLE(display, context, 0.0f, 1.0f, 0.0f, 1.0f);
    GL_ClearContextANGLE(display, context, GL_COLOR_BUFFER_BIT);

    GLColor pixel = GLColor::transparentBlack;
    GL_ReadPixelsContextANGLE(display, context, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel);
    EXPECT_EQ(GLColor::green, pixel);

    // Draw a red quad with a shader compiled and linked through GL_*ContextANGLE.
    const char *vsSource =
        "attribute vec2 a_pos;\n"
        "void main() { gl_Position = vec4(a_pos, 0.0, 1.0); }\n";
    const char *fsSource =
        "precision mediump float;\n"
        "void main() { gl_FragColor = vec4(1.0, 0.0, 0.0, 1.0); }\n";

    GLuint vs = GL_CreateShaderContextANGLE(display, context, GL_VERTEX_SHADER);
    GL_ShaderSourceContextANGLE(display, context, vs, 1, &vsSource, nullptr);
    GL_CompileShaderContextANGLE(display, context, vs);
    GLint compiled = 0;
    GL_GetShaderivContextANGLE(display, context, vs, GL_COMPILE_STATUS, &compiled);
    ASSERT_NE(0, compiled);

    GLuint fs = GL_CreateShaderContextANGLE(display, context, GL_FRAGMENT_SHADER);
    GL_ShaderSourceContextANGLE(display, context, fs, 1, &fsSource, nullptr);
    GL_CompileShaderContextANGLE(display, context, fs);
    GL_GetShaderivContextANGLE(display, context, fs, GL_COMPILE_STATUS, &compiled);
    ASSERT_NE(0, compiled);

    GLuint prog = GL_CreateProgramContextANGLE(display, context);
    GL_AttachShaderContextANGLE(display, context, prog, vs);
    GL_AttachShaderContextANGLE(display, context, prog, fs);
    GL_BindAttribLocationContextANGLE(display, context, prog, 0, "a_pos");
    GL_LinkProgramContextANGLE(display, context, prog);
    GLint linked = 0;
    GL_GetProgramivContextANGLE(display, context, prog, GL_LINK_STATUS, &linked);
    ASSERT_NE(0, linked);

    const float quadVerts[] = {
        -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f,
    };
    GLuint vbo = 0;
    GL_GenBuffersContextANGLE(display, context, 1, &vbo);
    GL_BindBufferContextANGLE(display, context, GL_ARRAY_BUFFER, vbo);
    GL_BufferDataContextANGLE(display, context, GL_ARRAY_BUFFER, sizeof(quadVerts), quadVerts,
                              GL_STATIC_DRAW);
    GL_UseProgramContextANGLE(display, context, prog);
    GL_EnableVertexAttribArrayContextANGLE(display, context, 0);
    GL_VertexAttribPointerContextANGLE(display, context, 0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    GL_DrawArraysContextANGLE(display, context, GL_TRIANGLE_STRIP, 0, 4);

    pixel = GLColor::transparentBlack;
    GL_ReadPixelsContextANGLE(display, context, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel);
    EXPECT_EQ(GLColor::red, pixel);

    // Also check glReadPixels through the normal entry point agrees.
    GLColor normalPixel = GLColor::transparentBlack;
    glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &normalPixel);
    EXPECT_EQ(GLColor::red, normalPixel);

    // Exercise ES3 entry points when on ES3+.
    if (getClientMajorVersion() >= 3)
    {
        GLuint vao = 0;
        GL_GenVertexArraysContextANGLE(display, context, 1, &vao);
        GL_BindVertexArrayContextANGLE(display, context, vao);
        EXPECT_GL_TRUE(GL_IsVertexArrayContextANGLE(display, context, vao));
        GL_BindVertexArrayContextANGLE(display, context, 0);
        GL_DeleteVertexArraysContextANGLE(display, context, 1, &vao);

        GLuint sampler = 0;
        GL_GenSamplersContextANGLE(display, context, 1, &sampler);
        GL_BindSamplerContextANGLE(display, context, 0, sampler);
        GL_SamplerParameteriContextANGLE(display, context, sampler, GL_TEXTURE_WRAP_S,
                                         GL_CLAMP_TO_EDGE);
        GLint wrapS = 0;
        GL_GetSamplerParameterivContextANGLE(display, context, sampler, GL_TEXTURE_WRAP_S, &wrapS);
        EXPECT_GLENUM_EQ(GL_CLAMP_TO_EDGE, wrapS);
        GL_BindSamplerContextANGLE(display, context, 0, 0);
        GL_DeleteSamplersContextANGLE(display, context, 1, &sampler);
    }

    // Validation errors through GL_*ContextANGLE are recorded on the context.
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_GetErrorContextANGLE(display, context));
    GL_EnableContextANGLE(display, context, 0xDEAD);
    EXPECT_GLENUM_EQ(GL_INVALID_ENUM, GL_GetErrorContextANGLE(display, context));
    EXPECT_GLENUM_EQ(GL_NO_ERROR, glGetError());

    GL_DeleteBuffersContextANGLE(display, context, 1, &vbo);
    GL_DeleteProgramContextANGLE(display, context, prog);
    GL_DeleteShaderContextANGLE(display, context, vs);
    GL_DeleteShaderContextANGLE(display, context, fs);
    GL_BindFramebufferContextANGLE(display, context, GL_FRAMEBUFFER, 0);
    GL_DeleteFramebuffersContextANGLE(display, context, 1, &fbo);
    GL_DeleteTexturesContextANGLE(display, context, 1, &tex);
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_GetErrorContextANGLE(display, context));
}

// Verify that when a context is lost, GL_*ContextANGLE records GL_CONTEXT_LOST on the passed
// context, and commands that accept a lost context continue to work without recording new errors.
TEST_P(EGLExplicitContextTest, ContextLostRecordedOnPassedContext)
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
    EGLContext extraContext =
        eglCreateContext(display, getEGLWindow()->getConfig(), EGL_NO_CONTEXT, attribs);
    ASSERT_NE(extraContext, EGL_NO_CONTEXT);

    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, extraContext));
    ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_explicit_context"));
    ASSERT_TRUE(IsGLExtensionEnabled("GL_CHROMIUM_lose_context"));
    const bool hasRobustnessKHR      = IsGLExtensionEnabled("GL_KHR_robustness");
    const bool hasParallelShaderComp = IsGLExtensionEnabled("GL_KHR_parallel_shader_compile");

    GLuint shader = GL_CreateShaderContextANGLE(display, extraContext, GL_VERTEX_SHADER);
    ASSERT_NE(0u, shader);

    GL_LoseContextCHROMIUMContextANGLE(display, extraContext, GL_GUILTY_CONTEXT_RESET_EXT,
                                       GL_INNOCENT_CONTEXT_RESET_EXT);
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_GetErrorContextANGLE(display, extraContext));

    // Commands that do not accept a lost context record GL_CONTEXT_LOST on extraContext and return
    // default values.
    GL_EnableContextANGLE(display, extraContext, GL_BLEND);
    EXPECT_GLENUM_EQ(GL_CONTEXT_LOST, GL_GetErrorContextANGLE(display, extraContext));
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_GetErrorContextANGLE(display, extraContext));

    EXPECT_EQ(0u, GL_CreateProgramContextANGLE(display, extraContext));
    EXPECT_GLENUM_EQ(GL_CONTEXT_LOST, GL_GetErrorContextANGLE(display, extraContext));

    // Polling queries that accept a lost context return completion/reset status as expected.
    if (hasParallelShaderComp)
    {
        GLint completionStatus = 0;
        GL_GetShaderivContextANGLE(display, extraContext, shader, GL_COMPLETION_STATUS_KHR,
                                   &completionStatus);
        EXPECT_GLENUM_EQ(GL_CONTEXT_LOST, GL_GetErrorContextANGLE(display, extraContext));
        EXPECT_GLENUM_EQ(GL_TRUE, completionStatus);
    }

    GLint shaderType = 0xBADF00D;
    GL_GetShaderivContextANGLE(display, extraContext, shader, GL_SHADER_TYPE, &shaderType);
    EXPECT_GLENUM_EQ(GL_CONTEXT_LOST, GL_GetErrorContextANGLE(display, extraContext));
    EXPECT_EQ(0xBADF00D, shaderType);

    if (hasRobustnessKHR)
    {
        EXPECT_GLENUM_EQ(GL_GUILTY_CONTEXT_RESET_KHR,
                         GL_GetGraphicsResetStatusKHRContextANGLE(display, extraContext));
        EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_GetErrorContextANGLE(display, extraContext));
    }

    ASSERT_TRUE(getEGLWindow()->makeCurrent());
    ASSERT_EGL_TRUE(eglDestroyContext(display, extraContext));
}

// Verify that default framebuffer 0 remains registered (with null surfaces) on a context that is no
// longer current, and that deleting a bound FBO rebinds framebuffer 0 and reports
// GL_INVALID_FRAMEBUFFER_OPERATION instead of crashing.
TEST_P(EGLExplicitContextTest, NonCurrentDefaultFramebufferAndDeleteBoundFramebuffer)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    EGLContext contextB = createExtraContext(display);
    ASSERT_NE(contextB, EGL_NO_CONTEXT);
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contextB));
    ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_explicit_context"));

    // Switch back to the window's context so contextB is no longer current.
    ASSERT_TRUE(getEGLWindow()->makeCurrent());

    // Framebuffer 0 is bound on contextB with no surface: draws/clears/reads fail with
    // GL_INVALID_FRAMEBUFFER_OPERATION instead of dereferencing null.
    EXPECT_GLENUM_EQ(GL_FRAMEBUFFER_UNDEFINED_OES,
                     GL_CheckFramebufferStatusContextANGLE(display, contextB, GL_FRAMEBUFFER));
    GL_ClearContextANGLE(display, contextB, GL_COLOR_BUFFER_BIT);
    EXPECT_GLENUM_EQ(GL_INVALID_FRAMEBUFFER_OPERATION, GL_GetErrorContextANGLE(display, contextB));

    GLColor pixel = GLColor::transparentBlack;
    GL_ReadPixelsContextANGLE(display, contextB, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel);
    EXPECT_GLENUM_EQ(GL_INVALID_FRAMEBUFFER_OPERATION, GL_GetErrorContextANGLE(display, contextB));

    // Create, bind, use, and then delete a scratch FBO while contextB is not current; deleting the
    // bound FBO rebinds framebuffer 0, which must remain valid and report incomplete.
    GLuint tex = 0;
    GLuint fbo = 0;
    GL_GenTexturesContextANGLE(display, contextB, 1, &tex);
    GL_BindTextureContextANGLE(display, contextB, GL_TEXTURE_2D, tex);
    // Robust resource initialization uses a zero-filled scratch buffer while not current.
    GL_TexImage2DContextANGLE(display, contextB, GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA,
                              GL_UNSIGNED_BYTE, nullptr);
    GL_GenFramebuffersContextANGLE(display, contextB, 1, &fbo);
    GL_BindFramebufferContextANGLE(display, contextB, GL_FRAMEBUFFER, fbo);
    GL_FramebufferTexture2DContextANGLE(display, contextB, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                        GL_TEXTURE_2D, tex, 0);
    ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE,
                     GL_CheckFramebufferStatusContextANGLE(display, contextB, GL_FRAMEBUFFER));

    GL_ClearColorContextANGLE(display, contextB, 0.0f, 0.0f, 1.0f, 1.0f);
    GL_ClearContextANGLE(display, contextB, GL_COLOR_BUFFER_BIT);
    GL_FlushContextANGLE(display, contextB);
    GL_FinishContextANGLE(display, contextB);
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_GetErrorContextANGLE(display, contextB));

    // Delete the bound FBO without rebinding 0 first.
    GL_DeleteFramebuffersContextANGLE(display, contextB, 1, &fbo);
    GL_DeleteTexturesContextANGLE(display, contextB, 1, &tex);
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_GetErrorContextANGLE(display, contextB));

    GLint drawFbo = -1;
    GL_GetIntegervContextANGLE(display, contextB, GL_FRAMEBUFFER_BINDING, &drawFbo);
    EXPECT_EQ(0, drawFbo);
    EXPECT_GLENUM_EQ(GL_FRAMEBUFFER_UNDEFINED_OES,
                     GL_CheckFramebufferStatusContextANGLE(display, contextB, GL_FRAMEBUFFER));
    GL_ClearContextANGLE(display, contextB, GL_COLOR_BUFFER_BIT);
    EXPECT_GLENUM_EQ(GL_INVALID_FRAMEBUFFER_OPERATION, GL_GetErrorContextANGLE(display, contextB));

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
    ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_explicit_context"));
    ASSERT_TRUE(IsGLExtensionEnabled("GL_CHROMIUM_lose_context"));

    // Make context A (the window context) current.
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ASSERT_GL_NO_ERROR();

    // Lose context B while context A is current on this thread.
    GL_LoseContextCHROMIUMContextANGLE(display, contextB, GL_GUILTY_CONTEXT_RESET_EXT,
                                       GL_INNOCENT_CONTEXT_RESET_EXT);
    GL_EnableContextANGLE(display, contextB, GL_BLEND);
    EXPECT_GLENUM_EQ(GL_CONTEXT_LOST, GL_GetErrorContextANGLE(display, contextB));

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
        ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_explicit_context"));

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
        GL_GenTexturesContextANGLE(display, contextB, 1, &tex);
        GL_BindTextureContextANGLE(display, contextB, GL_TEXTURE_2D, tex);
        GL_TexImage2DContextANGLE(display, contextB, GL_TEXTURE_2D, 0, GL_RGBA, 8, 8, 0, GL_RGBA,
                                  GL_UNSIGNED_BYTE, nullptr);
        GL_GenFramebuffersContextANGLE(display, contextB, 1, &fbo);
        GL_BindFramebufferContextANGLE(display, contextB, GL_FRAMEBUFFER, fbo);
        GL_FramebufferTexture2DContextANGLE(display, contextB, GL_FRAMEBUFFER,
                                            GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        GL_ClearColorContextANGLE(display, contextB, 1.0f, 0.0f, 0.0f, 1.0f);
        GL_ClearContextANGLE(display, contextB, GL_COLOR_BUFFER_BIT);
        GL_FinishContextANGLE(display, contextB);
        EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_GetErrorContextANGLE(display, contextB));

        ASSERT_EGL_TRUE(eglDestroyContext(display, contextB));
    }

    ASSERT_TRUE(getEGLWindow()->makeCurrent());
}

// Verify calling GL_*ContextANGLE on a non-current context from a fresh thread that has never
// invoked an EGL entry point initializes Display TLS cleanly.
TEST_P(EGLExplicitContextTest, NonCurrentExplicitContextFromFreshThread)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));

    EGLContext contextB = createExtraContext(display);
    ASSERT_NE(contextB, EGL_NO_CONTEXT);
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contextB));
    ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_explicit_context"));
    ASSERT_TRUE(getEGLWindow()->makeCurrent());

    GLColor pixel = GLColor::transparentBlack;
    GLenum err    = GL_INVALID_OPERATION;

    std::thread worker([&]() {
        GLuint tex = 0;
        GLuint fbo = 0;
        GL_GenTexturesContextANGLE(display, contextB, 1, &tex);
        GL_BindTextureContextANGLE(display, contextB, GL_TEXTURE_2D, tex);
        GL_TexImage2DContextANGLE(display, contextB, GL_TEXTURE_2D, 0, GL_RGBA, 8, 8, 0, GL_RGBA,
                                  GL_UNSIGNED_BYTE, nullptr);
        GL_GenFramebuffersContextANGLE(display, contextB, 1, &fbo);
        GL_BindFramebufferContextANGLE(display, contextB, GL_FRAMEBUFFER, fbo);
        GL_FramebufferTexture2DContextANGLE(display, contextB, GL_FRAMEBUFFER,
                                            GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        GL_ViewportContextANGLE(display, contextB, 0, 0, 8, 8);
        GL_ClearColorContextANGLE(display, contextB, 0.0f, 1.0f, 0.0f, 1.0f);
        GL_ClearContextANGLE(display, contextB, GL_COLOR_BUFFER_BIT);
        GL_ReadPixelsContextANGLE(display, contextB, 4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel);
        GL_DeleteFramebuffersContextANGLE(display, contextB, 1, &fbo);
        GL_DeleteTexturesContextANGLE(display, contextB, 1, &tex);
        GL_FinishContextANGLE(display, contextB);
        err = GL_GetErrorContextANGLE(display, contextB);
    });
    worker.join();

    EXPECT_EQ(GLColor::green, pixel);
    EXPECT_GLENUM_EQ(GL_NO_ERROR, err);

    ASSERT_EGL_TRUE(eglDestroyContext(display, contextB));
}

// Verify zero-filled/scratch buffer allocation, return, and pool trimming across non-current
// explicit contexts on glFlush, glFinish, and eglWaitUntilWorkScheduledANGLE.
TEST_P(EGLExplicitContextTest, NonCurrentScratchBufferReturnAndReuse)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ASSERT_TRUE(IsEGLDisplayExtensionEnabled(display, "EGL_KHR_surfaceless_context"));
    const bool hasWaitScheduled =
        IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_wait_until_work_scheduled");

    EGLContext contextA = createExtraContext(display);
    EGLContext contextB = createExtraContext(display);
    ASSERT_NE(contextA, EGL_NO_CONTEXT);
    ASSERT_NE(contextB, EGL_NO_CONTEXT);
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contextA));
    ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_explicit_context"));
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contextB));
    ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_explicit_context"));
    ASSERT_EGL_TRUE(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));

    // Uninitialized glBufferData with robust resource initialization uses getZeroFilledBuffer().
    GLuint bufA = 0;
    GLuint bufB = 0;
    GL_GenBuffersContextANGLE(display, contextA, 1, &bufA);
    GL_BindBufferContextANGLE(display, contextA, GL_ARRAY_BUFFER, bufA);
    GL_BufferDataContextANGLE(display, contextA, GL_ARRAY_BUFFER, 4096, nullptr, GL_STATIC_DRAW);
    GL_FlushContextANGLE(display, contextA);

    GL_GenBuffersContextANGLE(display, contextB, 1, &bufB);
    GL_BindBufferContextANGLE(display, contextB, GL_ARRAY_BUFFER, bufB);
    GL_BufferDataContextANGLE(display, contextB, GL_ARRAY_BUFFER, 4096, nullptr, GL_STATIC_DRAW);
    if (hasWaitScheduled)
    {
        eglWaitUntilWorkScheduledANGLE(display);
        EXPECT_EGL_SUCCESS();
    }
    else
    {
        GL_FinishContextANGLE(display, contextB);
    }

    GL_DeleteBuffersContextANGLE(display, contextA, 1, &bufA);
    GL_DeleteBuffersContextANGLE(display, contextB, 1, &bufB);
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_GetErrorContextANGLE(display, contextA));
    EXPECT_GLENUM_EQ(GL_NO_ERROR, GL_GetErrorContextANGLE(display, contextB));

    ASSERT_TRUE(getEGLWindow()->makeCurrent());
    ASSERT_EGL_TRUE(eglDestroyContext(display, contextA));
    ASSERT_EGL_TRUE(eglDestroyContext(display, contextB));
}

// Helper holding a non-current explicit context with a color FBO and a simple quad program.
struct OffscreenExplicitContext
{
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext eglCtx  = EGL_NO_CONTEXT;
    GLuint tex         = 0;
    GLuint fbo         = 0;
    GLuint vs          = 0;
    GLuint fs          = 0;
    GLuint program     = 0;
    GLint colorLoc     = -1;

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
        ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_explicit_context"));

        GL_GenTexturesContextANGLE(display, eglCtx, 1, &tex);
        GL_BindTextureContextANGLE(display, eglCtx, GL_TEXTURE_2D, tex);
        GL_TexImage2DContextANGLE(display, eglCtx, GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA,
                                  GL_UNSIGNED_BYTE, nullptr);
        GL_TexParameteriContextANGLE(display, eglCtx, GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                                     GL_NEAREST);
        GL_TexParameteriContextANGLE(display, eglCtx, GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
                                     GL_NEAREST);

        GL_GenFramebuffersContextANGLE(display, eglCtx, 1, &fbo);
        GL_BindFramebufferContextANGLE(display, eglCtx, GL_FRAMEBUFFER, fbo);
        GL_FramebufferTexture2DContextANGLE(display, eglCtx, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                            GL_TEXTURE_2D, tex, 0);
        ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE,
                         GL_CheckFramebufferStatusContextANGLE(display, eglCtx, GL_FRAMEBUFFER));
        GL_ViewportContextANGLE(display, eglCtx, 0, 0, 16, 16);

        const char *vsSrc =
            "attribute vec2 a_pos;\n"
            "void main() { gl_Position = vec4(a_pos, 0.0, 1.0); }\n";
        const char *fsSrc =
            "precision mediump float;\n"
            "uniform vec4 u_color;\n"
            "void main() { gl_FragColor = u_color; }\n";

        vs = GL_CreateShaderContextANGLE(display, eglCtx, GL_VERTEX_SHADER);
        GL_ShaderSourceContextANGLE(display, eglCtx, vs, 1, &vsSrc, nullptr);
        GL_CompileShaderContextANGLE(display, eglCtx, vs);
        fs = GL_CreateShaderContextANGLE(display, eglCtx, GL_FRAGMENT_SHADER);
        GL_ShaderSourceContextANGLE(display, eglCtx, fs, 1, &fsSrc, nullptr);
        GL_CompileShaderContextANGLE(display, eglCtx, fs);
        program = GL_CreateProgramContextANGLE(display, eglCtx);
        GL_AttachShaderContextANGLE(display, eglCtx, program, vs);
        GL_AttachShaderContextANGLE(display, eglCtx, program, fs);
        GL_BindAttribLocationContextANGLE(display, eglCtx, program, 0, "a_pos");
        GL_LinkProgramContextANGLE(display, eglCtx, program);
        GLint linked = 0;
        GL_GetProgramivContextANGLE(display, eglCtx, program, GL_LINK_STATUS, &linked);
        ASSERT_NE(0, linked);
        colorLoc = GL_GetUniformLocationContextANGLE(display, eglCtx, program, "u_color");
        ASSERT_NE(-1, colorLoc);
        GL_UseProgramContextANGLE(display, eglCtx, program);
    }

    void destroy()
    {
        if (eglCtx != EGL_NO_CONTEXT && display != EGL_NO_DISPLAY)
        {
            GL_DeleteProgramContextANGLE(display, eglCtx, program);
            GL_DeleteShaderContextANGLE(display, eglCtx, vs);
            GL_DeleteShaderContextANGLE(display, eglCtx, fs);
            GL_DeleteFramebuffersContextANGLE(display, eglCtx, 1, &fbo);
            GL_DeleteTexturesContextANGLE(display, eglCtx, 1, &tex);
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
    GL_GenBuffersContextANGLE(display, ctxA.eglCtx, 1, &vboA);
    GL_BindBufferContextANGLE(display, ctxA.eglCtx, GL_ARRAY_BUFFER, vboA);
    GL_BufferDataContextANGLE(display, ctxA.eglCtx, GL_ARRAY_BUFFER, sizeof(quad), quad,
                              GL_STATIC_DRAW);
    GL_EnableVertexAttribArrayContextANGLE(display, ctxA.eglCtx, 0);
    GL_VertexAttribPointerContextANGLE(display, ctxA.eglCtx, 0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    GL_GenBuffersContextANGLE(display, ctxB.eglCtx, 1, &vboB);
    GL_BindBufferContextANGLE(display, ctxB.eglCtx, GL_ARRAY_BUFFER, vboB);
    GL_BufferDataContextANGLE(display, ctxB.eglCtx, GL_ARRAY_BUFFER, sizeof(quad), quad,
                              GL_STATIC_DRAW);
    GL_EnableVertexAttribArrayContextANGLE(display, ctxB.eglCtx, 0);
    GL_VertexAttribPointerContextANGLE(display, ctxB.eglCtx, 0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

    // Flush setup work so both contexts start with no open command buffer.
    GL_FinishContextANGLE(display, ctxA.eglCtx);
    GL_FinishContextANGLE(display, ctxB.eglCtx);

    // Context A draws red WITHOUT flushing.
    GL_Uniform4fContextANGLE(display, ctxA.eglCtx, ctxA.colorLoc, 1.0f, 0.0f, 0.0f, 1.0f);
    GL_DrawArraysContextANGLE(display, ctxA.eglCtx, GL_TRIANGLE_STRIP, 0, 4);

    // Context B draws green and reads back immediately (no eglMakeCurrent, no flush on A).
    GL_Uniform4fContextANGLE(display, ctxB.eglCtx, ctxB.colorLoc, 0.0f, 1.0f, 0.0f, 1.0f);
    GL_DrawArraysContextANGLE(display, ctxB.eglCtx, GL_TRIANGLE_STRIP, 0, 4);

    GLColor pixelB = GLColor::transparentBlack;
    GL_ReadPixelsContextANGLE(display, ctxB.eglCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixelB);
    EXPECT_EQ(GLColor::green, pixelB);

    GLColor pixelA = GLColor::transparentBlack;
    GL_ReadPixelsContextANGLE(display, ctxA.eglCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixelA);
    EXPECT_EQ(GLColor::red, pixelA);

    GL_DeleteBuffersContextANGLE(display, ctxA.eglCtx, 1, &vboA);
    GL_DeleteBuffersContextANGLE(display, ctxB.eglCtx, 1, &vboB);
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

    GL_FinishContextANGLE(display, ctxA.eglCtx);
    GL_FinishContextANGLE(display, ctxB.eglCtx);

    // Context A clears and inserts a GL fence sync without flushing.
    GL_ClearColorContextANGLE(display, ctxA.eglCtx, 1.0f, 0.0f, 0.0f, 1.0f);
    GL_ClearContextANGLE(display, ctxA.eglCtx, GL_COLOR_BUFFER_BIT);
    GLsync syncA = GL_FenceSyncContextANGLE(display, ctxA.eglCtx, GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    ASSERT_NE(nullptr, syncA);

    // Context B clears and calls glFinish; starting B's command buffer commits A's buffer first.
    GL_ClearColorContextANGLE(display, ctxB.eglCtx, 0.0f, 1.0f, 0.0f, 1.0f);
    GL_ClearContextANGLE(display, ctxB.eglCtx, GL_COLOR_BUFFER_BIT);
    GL_FinishContextANGLE(display, ctxB.eglCtx);

    GLint status = GL_UNSIGNALED;
    GL_GetSyncivContextANGLE(display, ctxA.eglCtx, syncA, GL_SYNC_STATUS, 1, nullptr, &status);
    EXPECT_GLENUM_EQ(GL_SIGNALED, status);
    EXPECT_GLENUM_EQ(GL_ALREADY_SIGNALED,
                     GL_ClientWaitSyncContextANGLE(display, ctxA.eglCtx, syncA, 0, 0));

    GL_DeleteSyncContextANGLE(display, ctxA.eglCtx, syncA);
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

    GLuint vs   = GL_CreateShaderContextANGLE(display, ctxA.eglCtx, GL_VERTEX_SHADER);
    GLuint fs   = GL_CreateShaderContextANGLE(display, ctxA.eglCtx, GL_FRAGMENT_SHADER);
    GLuint prog = GL_CreateProgramContextANGLE(display, ctxA.eglCtx);
    GL_ShaderSourceContextANGLE(display, ctxA.eglCtx, vs, 1, &vsColor, nullptr);
    GL_CompileShaderContextANGLE(display, ctxA.eglCtx, vs);
    GL_ShaderSourceContextANGLE(display, ctxA.eglCtx, fs, 1, &fsColor, nullptr);
    GL_CompileShaderContextANGLE(display, ctxA.eglCtx, fs);
    GL_AttachShaderContextANGLE(display, ctxA.eglCtx, prog, vs);
    GL_AttachShaderContextANGLE(display, ctxA.eglCtx, prog, fs);
    GL_BindAttribLocationContextANGLE(display, ctxA.eglCtx, prog, 0, "a_pos");
    GL_BindAttribLocationContextANGLE(display, ctxA.eglCtx, prog, 1, "a_color");
    GL_LinkProgramContextANGLE(display, ctxA.eglCtx, prog);
    GL_UseProgramContextANGLE(display, ctxA.eglCtx, prog);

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
    GL_GenBuffersContextANGLE(display, ctxA.eglCtx, 1, &vbo);
    GL_BindBufferContextANGLE(display, ctxA.eglCtx, GL_ARRAY_BUFFER, vbo);
    GL_BufferDataContextANGLE(display, ctxA.eglCtx, GL_ARRAY_BUFFER, sizeof(leftRed), leftRed,
                              GL_DYNAMIC_DRAW);
    GL_EnableVertexAttribArrayContextANGLE(display, ctxA.eglCtx, 0);
    GL_EnableVertexAttribArrayContextANGLE(display, ctxA.eglCtx, 1);
    GL_VertexAttribPointerContextANGLE(display, ctxA.eglCtx, 0, 2, GL_FLOAT, GL_FALSE,
                                       sizeof(Vertex), nullptr);
    GL_VertexAttribPointerContextANGLE(display, ctxA.eglCtx, 1, 4, GL_FLOAT, GL_FALSE,
                                       sizeof(Vertex),
                                       reinterpret_cast<const void *>(2 * sizeof(float)));

    GL_ClearColorContextANGLE(display, ctxA.eglCtx, 0.0f, 0.0f, 0.0f, 1.0f);
    GL_ClearContextANGLE(display, ctxA.eglCtx, GL_COLOR_BUFFER_BIT);
    GL_FinishContextANGLE(display, ctxA.eglCtx);
    GL_FinishContextANGLE(display, ctxB.eglCtx);

    // Draw left half red on A without flushing.
    GL_DrawArraysContextANGLE(display, ctxA.eglCtx, GL_TRIANGLE_STRIP, 0, 4);

    // B clears and finishes.
    GL_ClearColorContextANGLE(display, ctxB.eglCtx, 0.0f, 0.0f, 1.0f, 1.0f);
    GL_ClearContextANGLE(display, ctxB.eglCtx, GL_COLOR_BUFFER_BIT);
    GL_FinishContextANGLE(display, ctxB.eglCtx);

    // Update the same VBO on A to draw the right half green.
    GL_BufferSubDataContextANGLE(display, ctxA.eglCtx, GL_ARRAY_BUFFER, 0, sizeof(rightGreen),
                                 rightGreen);
    GL_DrawArraysContextANGLE(display, ctxA.eglCtx, GL_TRIANGLE_STRIP, 0, 4);

    GLColor leftPixel  = GLColor::transparentBlack;
    GLColor rightPixel = GLColor::transparentBlack;
    GL_ReadPixelsContextANGLE(display, ctxA.eglCtx, 4, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                              &leftPixel);
    GL_ReadPixelsContextANGLE(display, ctxA.eglCtx, 12, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                              &rightPixel);
    EXPECT_EQ(GLColor::red, leftPixel);
    EXPECT_EQ(GLColor::green, rightPixel);

    GL_DeleteBuffersContextANGLE(display, ctxA.eglCtx, 1, &vbo);
    GL_DeleteProgramContextANGLE(display, ctxA.eglCtx, prog);
    GL_DeleteShaderContextANGLE(display, ctxA.eglCtx, vs);
    GL_DeleteShaderContextANGLE(display, ctxA.eglCtx, fs);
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

    GL_FinishContextANGLE(display, ctxA.eglCtx);
    GL_FinishContextANGLE(display, ctxB.eglCtx);

    // Leave ctxA with an open uncommitted command buffer and immediately destroy its EGLContext.
    GL_ClearColorContextANGLE(display, ctxA.eglCtx, 1.0f, 0.0f, 0.0f, 1.0f);
    GL_ClearContextANGLE(display, ctxA.eglCtx, GL_COLOR_BUFFER_BIT);
    ASSERT_EGL_TRUE(eglDestroyContext(display, ctxA.eglCtx));
    ctxA.eglCtx = EGL_NO_CONTEXT;

    // Now record and read back on ctxB; must not touch the destroyed ctxA pointer.
    GL_ClearColorContextANGLE(display, ctxB.eglCtx, 0.0f, 1.0f, 0.0f, 1.0f);
    GL_ClearContextANGLE(display, ctxB.eglCtx, GL_COLOR_BUFFER_BIT);
    GLColor pixelB = GLColor::transparentBlack;
    GL_ReadPixelsContextANGLE(display, ctxB.eglCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixelB);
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

    GL_ClearColorContextANGLE(display, ctxA.eglCtx, 1.0f, 0.0f, 0.0f, 1.0f);
    GL_ClearContextANGLE(display, ctxA.eglCtx, GL_COLOR_BUFFER_BIT);

    GL_ClearColorContextANGLE(display, ctxB.eglCtx, 0.0f, 0.0f, 1.0f, 1.0f);
    GL_ClearContextANGLE(display, ctxB.eglCtx, GL_COLOR_BUFFER_BIT);

    eglWaitUntilWorkScheduledANGLE(display);
    EXPECT_EGL_SUCCESS();

    GLColor pixelA = GLColor::transparentBlack;
    GLColor pixelB = GLColor::transparentBlack;
    GL_ReadPixelsContextANGLE(display, ctxA.eglCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixelA);
    GL_ReadPixelsContextANGLE(display, ctxB.eglCtx, 8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixelB);
    EXPECT_EQ(GLColor::red, pixelA);
    EXPECT_EQ(GLColor::blue, pixelB);

    ctxA.destroy();
    ctxB.destroy();
    ASSERT_TRUE(getEGLWindow()->makeCurrent());
}

}  // anonymous namespace

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLExplicitContextTest);
ANGLE_INSTANTIATE_TEST(EGLExplicitContextTest,
                       ES2_METAL(),
                       ES3_METAL(),
                       ES2_WEBGPU(),
                       ES3_WEBGPU());
