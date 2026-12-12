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

}  // anonymous namespace

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(EGLExplicitContextTest);
ANGLE_INSTANTIATE_TEST(EGLExplicitContextTest,
                       ES2_METAL(),
                       ES3_METAL(),
                       ES2_WEBGPU(),
                       ES3_WEBGPU());
