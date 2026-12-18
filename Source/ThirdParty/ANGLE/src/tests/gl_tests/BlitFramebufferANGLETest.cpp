//
// Copyright 2015 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include <array>

#include "common/mathutil.h"
#include "common/unsafe_buffers.h"
#include "test_utils/ANGLETest.h"
#include "test_utils/gl_raii.h"

using namespace angle;

namespace
{
class BlitFramebufferANGLETest : public ANGLETest<>
{
  protected:
    BlitFramebufferANGLETest()
    {
        setWindowWidth(64);
        setWindowHeight(32);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setConfigDepthBits(24);
        setConfigStencilBits(8);

        mCheckerProgram = 0;
        mBlueProgram    = 0;
        mRedProgram     = 0;

        mOriginalFBO = 0;

        mUserFBO                = 0;
        mUserColorBuffer        = 0;
        mUserDepthStencilBuffer = 0;

        mSmallFBO                = 0;
        mSmallColorBuffer        = 0;
        mSmallDepthStencilBuffer = 0;

        mColorOnlyFBO         = 0;
        mColorOnlyColorBuffer = 0;

        mDiffFormatFBO         = 0;
        mDiffFormatColorBuffer = 0;

        mDiffSizeFBO         = 0;
        mDiffSizeColorBuffer = 0;

        mMRTFBO          = 0;
        mMRTColorBuffer0 = 0;
        mMRTColorBuffer1 = 0;

        mRGBAColorbuffer              = 0;
        mRGBAFBO                      = 0;
        mRGBAMultisampledRenderbuffer = 0;
        mRGBAMultisampledFBO          = 0;

        mBGRAColorbuffer              = 0;
        mBGRAFBO                      = 0;
        mBGRAMultisampledRenderbuffer = 0;
        mBGRAMultisampledFBO          = 0;
    }

    void testSetUp() override
    {
        mCheckerProgram =
            CompileProgram(essl1_shaders::vs::Passthrough(), essl1_shaders::fs::Checkered());
        mBlueProgram = CompileProgram(essl1_shaders::vs::Simple(), essl1_shaders::fs::Blue());
        mRedProgram  = CompileProgram(essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());
        if (mCheckerProgram == 0 || mBlueProgram == 0 || mRedProgram == 0)
        {
            FAIL() << "shader compilation failed.";
        }

        EXPECT_GL_NO_ERROR();

        GLint originalFBO;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &originalFBO);
        if (originalFBO >= 0)
        {
            mOriginalFBO = (GLuint)originalFBO;
        }

        GLenum format = GL_RGBA;

        glGenFramebuffers(1, &mUserFBO);
        glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);
        glGenTextures(1, &mUserColorBuffer);
        glGenRenderbuffers(1, &mUserDepthStencilBuffer);
        glBindTexture(GL_TEXTURE_2D, mUserColorBuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                               mUserColorBuffer, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, format, getWindowWidth(), getWindowHeight(), 0, format,
                     GL_UNSIGNED_BYTE, nullptr);
        glBindRenderbuffer(GL_RENDERBUFFER, mUserDepthStencilBuffer);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8_OES, getWindowWidth(),
                              getWindowHeight());
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                                  mUserDepthStencilBuffer);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                                  mUserDepthStencilBuffer);

        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        ASSERT_GL_NO_ERROR();

        glGenFramebuffers(1, &mSmallFBO);
        glBindFramebuffer(GL_FRAMEBUFFER, mSmallFBO);
        glGenTextures(1, &mSmallColorBuffer);
        glGenRenderbuffers(1, &mSmallDepthStencilBuffer);
        glBindTexture(GL_TEXTURE_2D, mSmallColorBuffer);
        glTexImage2D(GL_TEXTURE_2D, 0, format, getWindowWidth() / 2, getWindowHeight() / 2, 0,
                     format, GL_UNSIGNED_BYTE, nullptr);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                               mSmallColorBuffer, 0);
        glBindRenderbuffer(GL_RENDERBUFFER, mSmallDepthStencilBuffer);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8_OES, getWindowWidth() / 2,
                              getWindowHeight() / 2);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                                  mSmallDepthStencilBuffer);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                                  mSmallDepthStencilBuffer);

        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        ASSERT_GL_NO_ERROR();

        glGenFramebuffers(1, &mColorOnlyFBO);
        glBindFramebuffer(GL_FRAMEBUFFER, mColorOnlyFBO);
        glGenTextures(1, &mColorOnlyColorBuffer);
        glBindTexture(GL_TEXTURE_2D, mColorOnlyColorBuffer);
        glTexImage2D(GL_TEXTURE_2D, 0, format, getWindowWidth(), getWindowHeight(), 0, format,
                     GL_UNSIGNED_BYTE, nullptr);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                               mColorOnlyColorBuffer, 0);

        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        ASSERT_GL_NO_ERROR();

        glGenFramebuffers(1, &mDiffFormatFBO);
        glBindFramebuffer(GL_FRAMEBUFFER, mDiffFormatFBO);
        glGenTextures(1, &mDiffFormatColorBuffer);
        glBindTexture(GL_TEXTURE_2D, mDiffFormatColorBuffer);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, getWindowWidth(), getWindowHeight(), 0, GL_RGB,
                     GL_UNSIGNED_SHORT_5_6_5, nullptr);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                               mDiffFormatColorBuffer, 0);

        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        ASSERT_GL_NO_ERROR();

        glGenFramebuffers(1, &mDiffSizeFBO);
        glBindFramebuffer(GL_FRAMEBUFFER, mDiffSizeFBO);
        glGenTextures(1, &mDiffSizeColorBuffer);
        glBindTexture(GL_TEXTURE_2D, mDiffSizeColorBuffer);
        glTexImage2D(GL_TEXTURE_2D, 0, format, getWindowWidth() * 2, getWindowHeight() * 2, 0,
                     format, GL_UNSIGNED_BYTE, nullptr);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                               mDiffSizeColorBuffer, 0);

        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        ASSERT_GL_NO_ERROR();

        if (IsGLExtensionEnabled("GL_EXT_draw_buffers"))
        {
            glGenFramebuffers(1, &mMRTFBO);
            glBindFramebuffer(GL_FRAMEBUFFER, mMRTFBO);
            glGenTextures(1, &mMRTColorBuffer0);
            glGenTextures(1, &mMRTColorBuffer1);
            glBindTexture(GL_TEXTURE_2D, mMRTColorBuffer0);
            glTexImage2D(GL_TEXTURE_2D, 0, format, getWindowWidth(), getWindowHeight(), 0, format,
                         GL_UNSIGNED_BYTE, nullptr);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D,
                                   mMRTColorBuffer0, 0);
            glBindTexture(GL_TEXTURE_2D, mMRTColorBuffer1);
            glTexImage2D(GL_TEXTURE_2D, 0, format, getWindowWidth(), getWindowHeight(), 0, format,
                         GL_UNSIGNED_BYTE, nullptr);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1_EXT, GL_TEXTURE_2D,
                                   mMRTColorBuffer1, 0);

            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
            ASSERT_GL_NO_ERROR();
        }

        if (IsGLExtensionEnabled("GL_ANGLE_framebuffer_multisample") &&
            IsGLExtensionEnabled("GL_OES_rgb8_rgba8"))
        {
            // RGBA single-sampled framebuffer
            glGenTextures(1, &mRGBAColorbuffer);
            glBindTexture(GL_TEXTURE_2D, mRGBAColorbuffer);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, getWindowWidth(), getWindowHeight(), 0, GL_RGBA,
                         GL_UNSIGNED_BYTE, nullptr);

            glGenFramebuffers(1, &mRGBAFBO);
            glBindFramebuffer(GL_FRAMEBUFFER, mRGBAFBO);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                   mRGBAColorbuffer, 0);

            ASSERT_GL_NO_ERROR();
            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

            // RGBA multisampled framebuffer
            glGenRenderbuffers(1, &mRGBAMultisampledRenderbuffer);
            glBindRenderbuffer(GL_RENDERBUFFER, mRGBAMultisampledRenderbuffer);
            glRenderbufferStorageMultisampleANGLE(GL_RENDERBUFFER, 1, GL_RGBA8, getWindowWidth(),
                                                  getWindowHeight());

            glGenFramebuffers(1, &mRGBAMultisampledFBO);
            glBindFramebuffer(GL_FRAMEBUFFER, mRGBAMultisampledFBO);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                      mRGBAMultisampledRenderbuffer);

            ASSERT_GL_NO_ERROR();
            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

            if (IsGLExtensionEnabled("GL_EXT_texture_format_BGRA8888"))
            {
                // BGRA single-sampled framebuffer
                glGenTextures(1, &mBGRAColorbuffer);
                glBindTexture(GL_TEXTURE_2D, mBGRAColorbuffer);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_BGRA_EXT, getWindowWidth(), getWindowHeight(), 0,
                             GL_BGRA_EXT, GL_UNSIGNED_BYTE, nullptr);

                glGenFramebuffers(1, &mBGRAFBO);
                glBindFramebuffer(GL_FRAMEBUFFER, mBGRAFBO);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                       mBGRAColorbuffer, 0);

                ASSERT_GL_NO_ERROR();
                ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

                // BGRA multisampled framebuffer
                glGenRenderbuffers(1, &mBGRAMultisampledRenderbuffer);
                glBindRenderbuffer(GL_RENDERBUFFER, mBGRAMultisampledRenderbuffer);
                glRenderbufferStorageMultisampleANGLE(GL_RENDERBUFFER, 1, GL_BGRA8_EXT,
                                                      getWindowWidth(), getWindowHeight());

                glGenFramebuffers(1, &mBGRAMultisampledFBO);
                glBindFramebuffer(GL_FRAMEBUFFER, mBGRAMultisampledFBO);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                          mBGRAMultisampledRenderbuffer);

                ASSERT_GL_NO_ERROR();
                ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
            }
        }

        glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);
    }

    void testTearDown() override
    {
        glDeleteProgram(mCheckerProgram);
        glDeleteProgram(mBlueProgram);
        glDeleteProgram(mRedProgram);

        glDeleteFramebuffers(1, &mUserFBO);
        glDeleteTextures(1, &mUserColorBuffer);
        glDeleteRenderbuffers(1, &mUserDepthStencilBuffer);

        glDeleteFramebuffers(1, &mSmallFBO);
        glDeleteTextures(1, &mSmallColorBuffer);
        glDeleteRenderbuffers(1, &mSmallDepthStencilBuffer);

        glDeleteFramebuffers(1, &mColorOnlyFBO);
        glDeleteTextures(1, &mSmallDepthStencilBuffer);

        glDeleteFramebuffers(1, &mDiffFormatFBO);
        glDeleteTextures(1, &mDiffFormatColorBuffer);

        glDeleteFramebuffers(1, &mDiffSizeFBO);
        glDeleteTextures(1, &mDiffSizeColorBuffer);

        if (IsGLExtensionEnabled("GL_EXT_draw_buffers"))
        {
            glDeleteFramebuffers(1, &mMRTFBO);
            glDeleteTextures(1, &mMRTColorBuffer0);
            glDeleteTextures(1, &mMRTColorBuffer1);
        }

        if (mRGBAColorbuffer != 0)
        {
            glDeleteTextures(1, &mRGBAColorbuffer);
        }

        if (mRGBAFBO != 0)
        {
            glDeleteFramebuffers(1, &mRGBAFBO);
        }

        if (mRGBAMultisampledRenderbuffer != 0)
        {
            glDeleteRenderbuffers(1, &mRGBAMultisampledRenderbuffer);
        }

        if (mRGBAMultisampledFBO != 0)
        {
            glDeleteFramebuffers(1, &mRGBAMultisampledFBO);
        }

        if (mBGRAColorbuffer != 0)
        {
            glDeleteTextures(1, &mBGRAColorbuffer);
        }

        if (mBGRAFBO != 0)
        {
            glDeleteFramebuffers(1, &mBGRAFBO);
        }

        if (mBGRAMultisampledRenderbuffer != 0)
        {
            glDeleteRenderbuffers(1, &mBGRAMultisampledRenderbuffer);
        }

        if (mBGRAMultisampledFBO != 0)
        {
            glDeleteFramebuffers(1, &mBGRAMultisampledFBO);
        }
    }

    void multisampleTestHelper(GLuint readFramebuffer, GLuint drawFramebuffer)
    {
        glClearColor(0.0, 1.0, 0.0, 1.0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, readFramebuffer);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        EXPECT_GL_NO_ERROR();

        glBindFramebuffer(GL_READ_FRAMEBUFFER, readFramebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFramebuffer);
        glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                               getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
        EXPECT_GL_NO_ERROR();

        glBindFramebuffer(GL_READ_FRAMEBUFFER, drawFramebuffer);
        EXPECT_PIXEL_EQ(getWindowWidth() / 4, getWindowHeight() / 4, 0, 255, 0, 255);
        EXPECT_PIXEL_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, 0, 255, 0, 255);
        EXPECT_PIXEL_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, 0, 255, 0, 255);
        EXPECT_PIXEL_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, 0, 255, 0, 255);
    }

    bool checkExtension(const std::string &extension)
    {
        if (!IsGLExtensionEnabled(extension))
        {
            std::cout << "Test skipped because " << extension << " not supported." << std::endl;
            return false;
        }

        return true;
    }

    void BlitStencilTestHelper(bool mesaYFlip)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

        if (mesaYFlip)
        {
            ASSERT_TRUE(IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));
            glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);
        }

        glClearColor(0.0, 1.0, 0.0, 1.0);
        glClearStencil(0x0);
        glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        // Scissor half the screen so we fill the stencil only halfway
        glScissor(0, 0, getWindowWidth(), getWindowHeight() / 2);
        glEnable(GL_SCISSOR_TEST);

        // fill the stencil buffer with 0x1
        glStencilFunc(GL_ALWAYS, 0x1, 0xFF);
        glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
        glEnable(GL_STENCIL_TEST);
        drawQuad(mRedProgram, essl1_shaders::PositionAttrib(), 0.3f);

        glDisable(GL_SCISSOR_TEST);

        glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);
        glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);

        // These clears are not useful in theory because we're copying over them, but its
        // helpful in debugging if we see white in any result.
        glClearColor(1.0, 1.0, 1.0, 1.0);
        glClearStencil(0x0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

        glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                               getWindowHeight(), GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                               GL_NEAREST);

        EXPECT_GL_NO_ERROR();

        glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);
        EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
        EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);

        glStencilFunc(GL_EQUAL, 0x1, 0xFF);  // only pass if stencil buffer at pixel reads 0x1

        drawQuad(mBlueProgram, essl1_shaders::PositionAttrib(),
                 0.8f);  // blue quad will draw if stencil buffer was copied

        glDisable(GL_STENCIL_TEST);

        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);
        EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
        EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);
    }

    GLuint mCheckerProgram;
    GLuint mBlueProgram;
    GLuint mRedProgram;

    GLuint mOriginalFBO;

    GLuint mUserFBO;
    GLuint mUserColorBuffer;
    GLuint mUserDepthStencilBuffer;

    GLuint mSmallFBO;
    GLuint mSmallColorBuffer;
    GLuint mSmallDepthStencilBuffer;

    GLuint mColorOnlyFBO;
    GLuint mColorOnlyColorBuffer;

    GLuint mDiffFormatFBO;
    GLuint mDiffFormatColorBuffer;

    GLuint mDiffSizeFBO;
    GLuint mDiffSizeColorBuffer;

    GLuint mMRTFBO;
    GLuint mMRTColorBuffer0;
    GLuint mMRTColorBuffer1;

    GLuint mRGBAColorbuffer;
    GLuint mRGBAFBO;
    GLuint mRGBAMultisampledRenderbuffer;
    GLuint mRGBAMultisampledFBO;

    GLuint mBGRAColorbuffer;
    GLuint mBGRAFBO;
    GLuint mBGRAMultisampledRenderbuffer;
    GLuint mBGRAMultisampledFBO;
};

// Draw to user-created framebuffer, blit whole-buffer color to original framebuffer.
TEST_P(BlitFramebufferANGLETest, BlitColorToDefault)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::yellow);
}

// Blit color to/from default framebuffer with Flip-X/Flip-Y.
TEST_P(BlitFramebufferANGLETest, BlitColorWithFlip)
{
    // OpenGL ES 3.0 or GL_NV_framebuffer_blit required for flip.
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 &&
                       !IsGLExtensionEnabled("GL_NV_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    // Blit to default with x-flip.
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);

    if (getClientMajorVersion() < 3)
    {
        glBlitFramebufferNV(0, 0, getWindowWidth(), getWindowHeight(), getWindowWidth(), 0, 0,
                            getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    else
    {
        glBlitFramebuffer(0, 0, getWindowWidth(), getWindowHeight(), getWindowWidth(), 0, 0,
                          getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);

    // Blit to default with y-flip.
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    if (getClientMajorVersion() < 3)
    {
        glBlitFramebufferNV(0, 0, getWindowWidth(), getWindowHeight(), 0, getWindowHeight(),
                            getWindowWidth(), 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    else
    {
        glBlitFramebuffer(0, 0, getWindowWidth(), getWindowHeight(), 0, getWindowHeight(),
                          getWindowWidth(), 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::blue);

    // Blit from default with x-flip.

    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    if (getClientMajorVersion() < 3)
    {
        glBlitFramebufferNV(0, 0, getWindowWidth(), getWindowHeight(), getWindowWidth(), 0, 0,
                            getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    else
    {
        glBlitFramebuffer(0, 0, getWindowWidth(), getWindowHeight(), getWindowWidth(), 0, 0,
                          getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::red);

    // Blit from default with y-flip.
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    if (getClientMajorVersion() < 3)
    {
        glBlitFramebufferNV(0, 0, getWindowWidth(), getWindowHeight(), 0, getWindowHeight(),
                            getWindowWidth(), 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    else
    {
        glBlitFramebuffer(0, 0, getWindowWidth(), getWindowHeight(), 0, getWindowHeight(),
                          getWindowWidth(), 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::yellow);
}

// Blit color to default framebuffer from another framebuffer with GL_MESA_framebuffer_flip_y.
TEST_P(BlitFramebufferANGLETest, BlitColorWithMesaYFlipSrc)
{
    // OpenGL ES 3.0 or GL_NV_framebuffer_blit required for flip.
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 &&
                       !IsGLExtensionEnabled("GL_NV_framebuffer_blit"));
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    EXPECT_GL_NO_ERROR();

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    // Blit to default from y-flipped.
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);

    const int fboTargetWidth  = getWindowHeight() / 2;
    const int fboTargetHeight = getWindowHeight() / 2;

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    if (getClientMajorVersion() < 3)
    {
        glBlitFramebufferNV(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, fboTargetWidth,
                            fboTargetHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    else
    {
        glBlitFramebuffer(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, fboTargetWidth,
                          fboTargetHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    EXPECT_PIXEL_COLOR_EQ(fboTargetWidth / 4, fboTargetHeight / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(fboTargetWidth / 4, 3 * fboTargetHeight / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * fboTargetWidth / 4, fboTargetHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * fboTargetWidth / 4, 3 * fboTargetHeight / 4, GLColor::yellow);
}

// Blit color to y-flipped with GL_MESA_framebuffer_flip_y framebuffer from normal framebuffer.
TEST_P(BlitFramebufferANGLETest, BlitColorWithMesaYFlipDst)
{
    // OpenGL ES 3.0 or GL_NV_framebuffer_blit required for flip.
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 &&
                       !IsGLExtensionEnabled("GL_NV_framebuffer_blit"));
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    // Blit to default from y-flipped.
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mUserFBO);

    glFramebufferParameteriMESA(GL_DRAW_FRAMEBUFFER_ANGLE, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);

    const int fboTargetWidth  = getWindowWidth() / 2;
    const int fboTargetHeight = getWindowHeight();

    glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    if (getClientMajorVersion() < 3)
    {
        glBlitFramebufferNV(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, fboTargetWidth,
                            fboTargetHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBlitFramebufferNV(0, 0, getWindowWidth(), getWindowHeight(), getWindowWidth() / 2, 0,
                            getWindowWidth(), getWindowHeight() / 2, GL_COLOR_BUFFER_BIT,
                            GL_NEAREST);
    }
    else
    {
        glBlitFramebuffer(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, fboTargetWidth,
                          fboTargetHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBlitFramebuffer(0, 0, getWindowWidth(), getWindowHeight(), getWindowWidth() / 2, 0,
                          getWindowWidth(), getWindowHeight() / 2, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    glFramebufferParameteriMESA(GL_DRAW_FRAMEBUFFER_ANGLE, GL_FRAMEBUFFER_FLIP_Y_MESA, 0);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    // Left side have inverted checker pattern.
    EXPECT_PIXEL_COLOR_EQ(fboTargetWidth / 4, fboTargetHeight / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(fboTargetWidth / 4, 3 * fboTargetHeight / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(3 * fboTargetWidth / 4, fboTargetHeight / 4, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(3 * fboTargetWidth / 4, 3 * fboTargetHeight / 4, GLColor::blue);

    // Right side is split to 2 parts where upper part have non y-flipped checker pattern and the
    // bottom one has white color.
    EXPECT_PIXEL_COLOR_EQ(5 * getWindowWidth() / 8, 5 * getWindowHeight() / 8, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(5 * getWindowWidth() / 8, 7 * getWindowHeight() / 8, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(7 * getWindowWidth() / 8, 5 * getWindowHeight() / 8, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(7 * getWindowWidth() / 8, 7 * getWindowHeight() / 8, GLColor::blue);

    EXPECT_PIXEL_RECT_EQ(4 * getWindowWidth() / 8, 0, getWindowWidth() / 4, getWindowHeight() / 2,
                         GLColor::white);
}

// Blit color to/from y-flipped with GL_MESA_framebuffer_flip_y framebuffers where dst framebuffer
// have different size.
TEST_P(BlitFramebufferANGLETest, BlitColorWithMesaYFlipSrcDst)
{
    // OpenGL ES 3.0 or GL_NV_framebuffer_blit required for flip.
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 &&
                       !IsGLExtensionEnabled("GL_NV_framebuffer_blit"));
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    // Create a custom framebuffer as the default one cannot be flipped.
    GLTexture tex0;
    glBindTexture(GL_TEXTURE_2D, tex0);
    const int fb0Width  = getWindowWidth() / 2;
    const int fb0Height = getWindowHeight() / 2;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, fb0Width, fb0Height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 nullptr);

    GLFramebuffer fb0;
    glBindFramebuffer(GL_FRAMEBUFFER, fb0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex0, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    // Blit to default from y-flipped.
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, fb0);

    glFramebufferParameteriMESA(GL_DRAW_FRAMEBUFFER_ANGLE, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);
    glFramebufferParameteriMESA(GL_READ_FRAMEBUFFER_ANGLE, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);

    const int fboTargetWidth  = fb0Width / 2;
    const int fboTargetHeight = fb0Height;

    glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    if (getClientMajorVersion() < 3)
    {
        glBlitFramebufferNV(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, fboTargetWidth,
                            fboTargetHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBlitFramebufferNV(0, 0, getWindowWidth(), getWindowHeight(), fb0Width / 2, 0, fb0Width,
                            fb0Height / 2, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    else
    {
        glBlitFramebuffer(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, fboTargetWidth,
                          fboTargetHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBlitFramebuffer(0, 0, getWindowWidth(), getWindowHeight(), fb0Width / 2, 0, fb0Width,
                          fb0Height / 2, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, fb0);

    glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 0);

    // Left side have inverted checker pattern.
    EXPECT_PIXEL_COLOR_EQ(fboTargetWidth / 4, fboTargetHeight / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(fboTargetWidth / 4, 3 * fboTargetHeight / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * fboTargetWidth / 4, fboTargetHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * fboTargetWidth / 4, 3 * fboTargetHeight / 4, GLColor::yellow);

    // Right side is split to 2 parts where upper part have y-flipped checker pattern and the
    // bottom one has white color.
    EXPECT_PIXEL_COLOR_EQ(5 * fb0Width / 8, 5 * fb0Height / 8, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(5 * fb0Width / 8, 7 * fb0Height / 8, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(7 * fb0Width / 8, 5 * fb0Height / 8, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(7 * fb0Width / 8, 7 * fb0Height / 8, GLColor::yellow);

    EXPECT_PIXEL_RECT_EQ(4 * fb0Width / 8, 0, fb0Width / 4, fb0Height / 2, GLColor::white);
}

// Same as BlitColorWithMesaYFlip but uses an integer buffer format.
TEST_P(BlitFramebufferANGLETest, BlitColorWithMesaYFlipInteger)
{
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3);
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    GLTexture tex0;
    glBindTexture(GL_TEXTURE_2D, tex0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8I, getWindowWidth(), getWindowHeight(), 0,
                 GL_RGBA_INTEGER, GL_BYTE, nullptr);

    GLFramebuffer fb0;
    glBindFramebuffer(GL_FRAMEBUFFER, fb0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex0, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    GLTexture tex1;
    glBindTexture(GL_TEXTURE_2D, tex1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8I, getWindowWidth(), getWindowHeight(), 0,
                 GL_RGBA_INTEGER, GL_BYTE, nullptr);

    GLFramebuffer fb1;
    glBindFramebuffer(GL_FRAMEBUFFER, fb1);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex1, 0);

    // Blit to default from y-flipped.
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, fb0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, fb1);

    const int fb1_target_width  = getWindowHeight() / 3;
    const int fb1_target_height = getWindowHeight() / 3;

    glClearColor(0.0f, 1.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glBlitFramebuffer(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, fb1_target_width,
                      fb1_target_height, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, fb1);

    // The colors outside the target must remain the same.
    EXPECT_PIXEL_8I(getWindowWidth() - 1, getWindowHeight() - 1, 0, 127, 127, 127);
    EXPECT_PIXEL_8I(getWindowWidth() - 1, 0, 0, 127, 127, 127);
    EXPECT_PIXEL_8I(0, getWindowHeight() - 1, 0, 127, 127, 127);
    EXPECT_PIXEL_8I(fb1_target_width, fb1_target_height, 0, 127, 127, 127);

    // While inside must change.
    EXPECT_PIXEL_8I(fb1_target_width / 4, fb1_target_height / 4, 127, 0, 0, 127);
    EXPECT_PIXEL_8I(fb1_target_width / 4, 3 * fb1_target_height / 4, 0, 127, 0, 127);
    EXPECT_PIXEL_8I(3 * fb1_target_width / 4, fb1_target_height / 4, 0, 0, 127, 127);
    EXPECT_PIXEL_8I(3 * fb1_target_width / 4, 3 * fb1_target_height / 4, 127, 127, 0, 127);

    // Blit from y-flipped to default.
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, fb1);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, fb0);

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    // Set y-flip flag so that y-flipped frame buffer blit to the original fbo in reverse. This
    // should result in flipping y back.
    glFramebufferParameteriMESA(GL_DRAW_FRAMEBUFFER_ANGLE, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glBlitFramebuffer(0, 0, fb1_target_width, fb1_target_height, 0, 0, getWindowWidth(),
                      getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);

    // And explicitly disable y-flip so that read does not implicitly use this flag.
    glFramebufferParameteriMESA(GL_DRAW_FRAMEBUFFER_ANGLE, GL_FRAMEBUFFER_FLIP_Y_MESA, 0);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, fb0);

    EXPECT_PIXEL_8I(getWindowWidth() / 4, getWindowHeight() / 4, 0, 127, 0, 127);
    EXPECT_PIXEL_8I(getWindowWidth() / 4, 3 * getWindowHeight() / 4, 127, 0, 0, 127);
    EXPECT_PIXEL_8I(3 * getWindowWidth() / 4, getWindowHeight() / 4, 127, 127, 0, 127);
    EXPECT_PIXEL_8I(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, 0, 0, 127, 127);
}

// Blit color between a user framebuffer with GL_FRAMEBUFFER_FLIP_Y_MESA and one without, both ways.
// The blit rectangles are in window coordinates (OpenGL ES 3.0 section 4.3.3), which are
// y-inverted in the attachment of the flipped framebuffer.
TEST_P(BlitFramebufferANGLETest, BlitColorBetweenMesaYFlippedAndUnflippedUserFramebuffers)
{
    // OpenGL ES 3.0 or GL_NV_framebuffer_blit required for glBlitFramebuffer.
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 &&
                       !IsGLExtensionEnabled("GL_NV_framebuffer_blit"));
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    constexpr GLsizei kSize = 8;
    // The rows of the source texture image from the first, two rows each.
    const GLColor kRowColors[4] = {GLColor::red, GLColor::green, GLColor::blue, GLColor::yellow};
    std::vector<GLColor> sourceData;
    for (GLsizei y = 0; y < kSize; ++y)
    {
        sourceData.insert(sourceData.end(), kSize, kRowColors[y / 2]);
    }

    for (bool flipSource : {false, true})
    {
        GLTexture sourceTexture;
        glBindTexture(GL_TEXTURE_2D, sourceTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kSize, kSize, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     sourceData.data());
        GLFramebuffer sourceFramebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, sourceFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sourceTexture,
                               0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, flipSource);

        GLTexture destTexture;
        glBindTexture(GL_TEXTURE_2D, destTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kSize, kSize, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     nullptr);
        GLFramebuffer destFramebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, destFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destTexture, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, !flipSource);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ASSERT_GL_NO_ERROR();

        // The bottom half of the source to the top half of the destination.
        glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, sourceFramebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, destFramebuffer);
        if (getClientMajorVersion() < 3)
        {
            glBlitFramebufferNV(0, 0, kSize, kSize / 2, 0, kSize / 2, kSize, kSize,
                                GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
        else
        {
            glBlitFramebuffer(0, 0, kSize, kSize / 2, 0, kSize / 2, kSize, kSize,
                              GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
        ASSERT_GL_NO_ERROR();

        // The bottom rows of a flipped source are the last rows of its texture image.
        const GLColor &bottomColor = flipSource ? kRowColors[3] : kRowColors[0];
        const GLColor &nextColor   = flipSource ? kRowColors[2] : kRowColors[1];

        glBindFramebuffer(GL_FRAMEBUFFER, destFramebuffer);
        EXPECT_PIXEL_RECT_EQ(0, 0, kSize, kSize / 2, GLColor::black);
        EXPECT_PIXEL_RECT_EQ(0, kSize / 2, kSize, 2, bottomColor);
        EXPECT_PIXEL_RECT_EQ(0, 3 * kSize / 4, kSize, 2, nextColor);

        // With the opposite flip, the destination has the rows in the reverse order.
        glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, flipSource);
        EXPECT_PIXEL_RECT_EQ(0, 0, kSize, 2, nextColor);
        EXPECT_PIXEL_RECT_EQ(0, 2, kSize, 2, bottomColor);
        EXPECT_PIXEL_RECT_EQ(0, kSize / 2, kSize, kSize / 2, GLColor::black);
        ASSERT_GL_NO_ERROR();
    }
}

// Draw to system framebuffer, blit whole-buffer color to user-created framebuffer.
TEST_P(BlitFramebufferANGLETest, ReverseColorBlit)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    // TODO(jmadill): Fix this. http://anglebug.com/42261451
    ANGLE_SKIP_TEST_IF(IsVulkan() && IsAndroid());

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mUserFBO);

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::yellow);
}

// blit from user-created FBO to system framebuffer, with the scissor test enabled.
TEST_P(BlitFramebufferANGLETest, ScissoredBlit)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);

    glClearColor(1.0, 1.0, 1.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glScissor(getWindowWidth() / 2, 0, getWindowWidth() / 2, getWindowHeight());
    glEnable(GL_SCISSOR_TEST);

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glDisable(GL_SCISSOR_TEST);

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::white);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::white);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::yellow);
}

// blit from system FBO to user-created framebuffer, with the scissor test enabled.
TEST_P(BlitFramebufferANGLETest, ReverseScissoredBlit)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mUserFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mOriginalFBO);

    glClearColor(1.0, 1.0, 1.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glScissor(getWindowWidth() / 2, 0, getWindowWidth() / 2, getWindowHeight());
    glEnable(GL_SCISSOR_TEST);

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glDisable(GL_SCISSOR_TEST);

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::white);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::white);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::yellow);
}

// blit from user-created FBO to system framebuffer, using region larger than buffer.
TEST_P(BlitFramebufferANGLETest, OversizedBlit)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);

    glClearColor(1.0, 1.0, 1.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glBlitFramebufferANGLE(0, 0, getWindowWidth() * 2, getWindowHeight() * 2, 0, 0,
                           getWindowWidth() * 2, getWindowHeight() * 2, GL_COLOR_BUFFER_BIT,
                           GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::yellow);
}

// blit from system FBO to user-created framebuffer, using region larger than buffer.
TEST_P(BlitFramebufferANGLETest, ReverseOversizedBlit)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mUserFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mOriginalFBO);

    glClearColor(1.0, 1.0, 1.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glBlitFramebufferANGLE(0, 0, getWindowWidth() * 2, getWindowHeight() * 2, 0, 0,
                           getWindowWidth() * 2, getWindowHeight() * 2, GL_COLOR_BUFFER_BIT,
                           GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::yellow);
}

// blit from user-created FBO to system framebuffer, with depth buffer.
TEST_P(BlitFramebufferANGLETest, BlitWithDepthUserToDefault)
{
    // TODO(http://anglebug.com/42264679): glBlitFramebufferANGLE() generates GL_INVALID_OPERATION
    // for the ES2_OpenGL backend.
    ANGLE_SKIP_TEST_IF(IsLinux() && IsIntel() && IsOpenGL());

    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glEnable(GL_DEPTH_TEST);

    EXPECT_GL_NO_ERROR();

    // Clear the first half of the screen
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, getWindowWidth(), getWindowHeight() / 2);

    glClearDepthf(0.1f);
    glClearColor(1.0, 0.0, 0.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Scissor the second half of the screen
    glScissor(0, getWindowHeight() / 2, getWindowWidth(), getWindowHeight() / 2);

    glClearDepthf(0.9f);
    glClearColor(0.0, 1.0, 0.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glDisable(GL_SCISSOR_TEST);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT,
                           GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    // if blit is happening correctly, this quad will draw only on the bottom half since it will
    // be behind on the first half and in front on the second half.
    drawQuad(mBlueProgram, essl1_shaders::PositionAttrib(), 0.5f);

    glDisable(GL_DEPTH_TEST);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::blue);
}

// blit from system FBO to user-created framebuffer, with depth buffer.
TEST_P(BlitFramebufferANGLETest, BlitWithDepthDefaultToUser)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glEnable(GL_DEPTH_TEST);

    EXPECT_GL_NO_ERROR();

    // Clear the first half of the screen
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, getWindowWidth(), getWindowHeight() / 2);

    glClearDepthf(0.1f);
    glClearColor(1.0, 0.0, 0.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Scissor the second half of the screen
    glScissor(0, getWindowHeight() / 2, getWindowWidth(), getWindowHeight() / 2);

    glClearDepthf(0.9f);
    glClearColor(0.0, 1.0, 0.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glDisable(GL_SCISSOR_TEST);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mUserFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mOriginalFBO);

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT,
                           GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    // if blit is happening correctly, this quad will draw only on the bottom half since it will be
    // behind on the first half and in front on the second half.
    drawQuad(mBlueProgram, essl1_shaders::PositionAttrib(), 0.5f);

    glDisable(GL_DEPTH_TEST);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::blue);
}

// blit from one region of the system fbo to another-- this should fail.
TEST_P(BlitFramebufferANGLETest, BlitSameBufferOriginal)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.3f);

    EXPECT_GL_NO_ERROR();

    glBlitFramebufferANGLE(0, 0, getWindowWidth() / 2, getWindowHeight(), getWindowWidth() / 2, 0,
                           getWindowWidth(), getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// blit from one region of the system fbo to another.
TEST_P(BlitFramebufferANGLETest, BlitSameBufferUser)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.3f);

    EXPECT_GL_NO_ERROR();

    glBlitFramebufferANGLE(0, 0, getWindowWidth() / 2, getWindowHeight(), getWindowWidth() / 2, 0,
                           getWindowWidth(), getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

TEST_P(BlitFramebufferANGLETest, BlitPartialColor)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.5f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);

    glClearColor(1.0, 1.0, 1.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glBlitFramebufferANGLE(0, 0, getWindowWidth() / 2, getWindowHeight() / 2, 0,
                           getWindowHeight() / 2, getWindowWidth() / 2, getWindowHeight(),
                           GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mOriginalFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::white);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::white);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::white);
}

TEST_P(BlitFramebufferANGLETest, BlitDifferentSizes)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.5f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mSmallFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);

    glClearColor(1.0, 1.0, 1.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mSmallFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);

    EXPECT_GL_NO_ERROR();
}

// Test that blit with missing attachments is ignored.
TEST_P(BlitFramebufferANGLETest, BlitWithMissingAttachments)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mColorOnlyFBO);

    glClear(GL_COLOR_BUFFER_BIT);
    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.3f);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mColorOnlyFBO);

    glClearColor(1.0, 1.0, 1.0, 1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    // No error if the read FBO has no depth attachment
    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT,
                           GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    // No error if the read FBO has no stencil attachment
    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                           GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    // No error if we read from a missing color attachment.  Create a temp attachment as
    // attachment1, then remove attachment 0.
    //
    // The same could be done with glReadBuffer, which requires ES3 (this test runs on ES2).
    GLTexture tempColor;
    glBindTexture(GL_TEXTURE_2D, tempColor);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, getWindowWidth(), getWindowHeight(), 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, tempColor, 0);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_READ_FRAMEBUFFER);
    EXPECT_GL_NO_ERROR();

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_NO_ERROR();
}

TEST_P(BlitFramebufferANGLETest, BlitStencil)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    BlitStencilTestHelper(false /* mesaFlipY */);
}

// Same as BlitStencil, but with y-flip flag set.
TEST_P(BlitFramebufferANGLETest, BlitStencilWithMesaYFlip)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit") ||
                       !IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    BlitStencilTestHelper(true /* mesaFlipY */);
}

// make sure that attempting to blit a partial depth buffer issues an error
TEST_P(BlitFramebufferANGLETest, BlitPartialDepthStencil)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.5f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);

    glBlitFramebufferANGLE(0, 0, getWindowWidth() / 2, getWindowHeight() / 2, 0, 0,
                           getWindowWidth() / 2, getWindowHeight() / 2, GL_DEPTH_BUFFER_BIT,
                           GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// Test blit with MRT framebuffers
TEST_P(BlitFramebufferANGLETest, BlitMRT)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    if (!IsGLExtensionEnabled("GL_EXT_draw_buffers"))
    {
        return;
    }

    GLenum drawBuffers[] = {GL_COLOR_ATTACHMENT0_EXT, GL_COLOR_ATTACHMENT1_EXT};

    glBindFramebuffer(GL_FRAMEBUFFER, mMRTFBO);
    glDrawBuffersEXT(2, drawBuffers);

    glBindFramebuffer(GL_FRAMEBUFFER, mColorOnlyFBO);

    glClear(GL_COLOR_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.8f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mColorOnlyFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mMRTFBO);

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, mMRTFBO);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::yellow);

    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1_EXT, GL_TEXTURE_2D, 0, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mMRTColorBuffer0,
                           0);

    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, getWindowHeight() / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, getWindowHeight() / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * getWindowWidth() / 4, 3 * getWindowHeight() / 4, GLColor::yellow);

    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mMRTColorBuffer0,
                           0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1_EXT, GL_TEXTURE_2D,
                           mMRTColorBuffer1, 0);
}

// Test multisampled framebuffer blits if supported
TEST_P(BlitFramebufferANGLETest, MultisampledRGBAToRGBA)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    if (!checkExtension("GL_ANGLE_framebuffer_multisample"))
        return;

    if (!checkExtension("GL_OES_rgb8_rgba8"))
        return;

    multisampleTestHelper(mRGBAMultisampledFBO, mRGBAFBO);
}

TEST_P(BlitFramebufferANGLETest, MultisampledRGBAToBGRA)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    if (!checkExtension("GL_ANGLE_framebuffer_multisample"))
        return;

    if (!checkExtension("GL_OES_rgb8_rgba8"))
        return;

    if (!checkExtension("GL_EXT_texture_format_BGRA8888"))
        return;

    multisampleTestHelper(mRGBAMultisampledFBO, mBGRAFBO);
}

TEST_P(BlitFramebufferANGLETest, MultisampledBGRAToRGBA)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    if (!checkExtension("GL_ANGLE_framebuffer_multisample"))
        return;

    if (!checkExtension("GL_OES_rgb8_rgba8"))
        return;

    if (!checkExtension("GL_EXT_texture_format_BGRA8888"))
        return;

    multisampleTestHelper(mBGRAMultisampledFBO, mRGBAFBO);
}

TEST_P(BlitFramebufferANGLETest, MultisampledBGRAToBGRA)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    if (!checkExtension("GL_ANGLE_framebuffer_multisample"))
        return;

    if (!checkExtension("GL_OES_rgb8_rgba8"))
        return;

    if (!checkExtension("GL_EXT_texture_format_BGRA8888"))
        return;

    multisampleTestHelper(mBGRAMultisampledFBO, mBGRAFBO);
}

// Make sure that attempts to stretch in a blit call issue an error
TEST_P(BlitFramebufferANGLETest, ErrorStretching)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.5f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);

    glBlitFramebufferANGLE(0, 0, getWindowWidth() / 2, getWindowHeight() / 2, 0, 0,
                           getWindowWidth(), getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// Make sure that attempts to flip in a blit call issue an error
TEST_P(BlitFramebufferANGLETest, ErrorFlipping)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.5f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);

    glBlitFramebufferANGLE(0, 0, getWindowWidth() / 2, getWindowHeight() / 2, getWindowWidth() / 2,
                           getWindowHeight() / 2, 0, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

TEST_P(BlitFramebufferANGLETest, Errors)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));

    glBindFramebuffer(GL_FRAMEBUFFER, mUserFBO);

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    drawQuad(mCheckerProgram, essl1_shaders::PositionAttrib(), 0.5f);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mOriginalFBO);
    glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, mUserFBO);

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_LINEAR);
    EXPECT_GL_ERROR(GL_INVALID_ENUM);

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT | 234, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mDiffFormatFBO);

    glBlitFramebufferANGLE(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                           getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
}

// TODO(geofflang): Fix the dependence on glBlitFramebufferANGLE without checks and assuming the
// default framebuffer is BGRA to enable the GL and GLES backends. (http://anglebug.com/42260299)

class BlitFramebufferTest : public ANGLETest<>
{
  protected:
    BlitFramebufferTest()
    {
        setWindowWidth(256);
        setWindowHeight(256);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setConfigDepthBits(24);
        setConfigStencilBits(8);
    }

    void initColorFBO(GLFramebuffer *fbo,
                      GLRenderbuffer *rbo,
                      GLenum rboFormat,
                      GLsizei width,
                      GLsizei height)
    {
        glBindRenderbuffer(GL_RENDERBUFFER, *rbo);
        glRenderbufferStorage(GL_RENDERBUFFER, rboFormat, width, height);

        glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, *rbo);
    }

    void initColorFBOWithCheckerPattern(GLFramebuffer *fbo,
                                        GLRenderbuffer *rbo,
                                        GLenum rboFormat,
                                        GLsizei width,
                                        GLsizei height)
    {
        initColorFBO(fbo, rbo, rboFormat, width, height);

        ANGLE_GL_PROGRAM(checkerProgram, essl1_shaders::vs::Passthrough(),
                         essl1_shaders::fs::Checkered());
        glViewport(0, 0, width, height);
        glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
        drawQuad(checkerProgram, essl1_shaders::PositionAttrib(), 0.5f);
    }

    void BlitDepthStencilPixelByPixelTestHelper(bool mesaYFlip)
    {
        if (mesaYFlip)
        {
            ASSERT_TRUE(IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));
        }

        ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());

        glViewport(0, 0, 128, 1);
        glEnable(GL_DEPTH_TEST);

        GLFramebuffer srcFramebuffer;
        GLRenderbuffer srcRenderbuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, srcFramebuffer);
        if (mesaYFlip)
            glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);
        glBindRenderbuffer(GL_RENDERBUFFER, srcRenderbuffer);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 128, 1);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                                  srcRenderbuffer);
        glClearDepthf(1.0f);
        glClear(GL_DEPTH_BUFFER_BIT);

        drawQuad(drawRed, essl1_shaders::PositionAttrib(), 0.0f, 0.5f);
        glViewport(0, 0, 256, 2);

        GLFramebuffer dstFramebuffer;
        GLRenderbuffer dstRenderbuffer;
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFramebuffer);
        glBindRenderbuffer(GL_RENDERBUFFER, dstRenderbuffer);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 256, 2);
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                                  dstRenderbuffer);

        GLTexture dstColor;
        glBindTexture(GL_TEXTURE_2D, dstColor);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 256, 2);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstColor, 0);

        glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
        glBlitFramebuffer(0, 0, 128, 1, 0, 0, 256, 2, GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                          GL_NEAREST);

        glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
        glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glDepthMask(false);
        glDepthFunc(GL_LESS);
        drawQuad(drawRed, essl1_shaders::PositionAttrib(), -0.01f, 0.5f);
        EXPECT_PIXEL_RECT_EQ(64, 0, 128, 1, GLColor::red);

        ANGLE_GL_PROGRAM(drawBlue, essl3_shaders::vs::Simple(), essl3_shaders::fs::Blue());
        glEnable(GL_DEPTH_TEST);
        glDepthMask(false);
        glDepthFunc(GL_GREATER);
        if (mesaYFlip)
            glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);
        drawQuad(drawBlue, essl1_shaders::PositionAttrib(), 0.01f, 0.5f);
        if (mesaYFlip)
            EXPECT_PIXEL_RECT_EQ(64, 0, 128, 1, GLColor::green);
        else
            EXPECT_PIXEL_RECT_EQ(64, 0, 128, 1, GLColor::blue);
    }

    // Test blitting between 3D textures and 2D array textures
    void test3DBlit(GLenum sourceTarget, GLenum destTarget)
    {
        constexpr int kTexWidth  = 4;
        constexpr int kTexHeight = 3;
        constexpr int kTexDepth  = 2;
        glViewport(0, 0, kTexWidth, kTexHeight);

        size_t size = kTexWidth * kTexHeight * kTexDepth;
        std::vector<uint32_t> sourceData(size);
        std::vector<uint32_t> destData(size);
        for (size_t i = 0; i < size; ++i)
        {
            sourceData[i] = i;
            destData[i]   = size - i;
        }

        // Create a source 3D texture and FBO.
        GLTexture sourceTexture;
        glBindTexture(sourceTarget, sourceTexture);
        glTexImage3D(sourceTarget, 0, GL_RGBA8, kTexWidth, kTexHeight, kTexDepth, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, sourceData.data());

        // Create a dest texture and FBO.
        GLTexture destTexture;
        glBindTexture(destTarget, destTexture);
        glTexImage3D(destTarget, 0, GL_RGBA8, kTexWidth, kTexHeight, kTexDepth, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, destData.data());

        for (int z = 0; z < kTexDepth; ++z)
        {
            ASSERT_GL_NO_ERROR();
            GLFramebuffer sourceFBO;
            glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFBO);
            glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, sourceTexture, 0,
                                      z);
            ASSERT_GL_NO_ERROR();

            GLFramebuffer destFBO;
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, destFBO);
            glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, destTexture, 0, z);
            ASSERT_GL_NO_ERROR();

            glBlitFramebuffer(0, 0, kTexWidth, kTexHeight, 0, 0, kTexWidth, kTexHeight,
                              GL_COLOR_BUFFER_BIT, GL_NEAREST);
            ASSERT_GL_NO_ERROR();
        }

        for (int z = 0; z < kTexDepth; ++z)
        {
            GLFramebuffer readFBO;
            glBindFramebuffer(GL_READ_FRAMEBUFFER, readFBO);
            glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, destTexture, 0, z);
            ASSERT_GL_NO_ERROR();

            glReadBuffer(GL_COLOR_ATTACHMENT0);
            for (int y = 0; y < kTexHeight; ++y)
            {
                for (int x = 0; x < kTexWidth; ++x)
                {
                    int index = x + kTexWidth * (y + z * kTexHeight);
                    EXPECT_PIXEL_COLOR_EQ(x, y, index);
                }
            }
        }
    }

    void initFBOWithProgramAndDepth(GLFramebuffer *fbo,
                                    GLRenderbuffer *colorRenderBuffer,
                                    GLenum colorFormat,
                                    GLRenderbuffer *depthRenderBuffer,
                                    GLenum depthFormat,
                                    GLsizei width,
                                    GLsizei height,
                                    GLuint program,
                                    float depthValue)
    {
        if (fbo != nullptr)
        {
            // Create renderbuffer
            glBindRenderbuffer(GL_RENDERBUFFER, *colorRenderBuffer);
            glRenderbufferStorage(GL_RENDERBUFFER, colorFormat, width, height);
            glBindRenderbuffer(GL_RENDERBUFFER, *depthRenderBuffer);
            glRenderbufferStorage(GL_RENDERBUFFER, depthFormat, width, height);

            // Create fbo
            glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                      *colorRenderBuffer);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                                      *depthRenderBuffer);
        }
        else
        {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }

        // draw with program
        glUseProgram(program);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClearDepthf(1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(true);
        drawQuad(program, essl1_shaders::PositionAttrib(), depthValue);
    }

    void drawWithDepthValue(std::array<Vector3, 6> &quadVertices, float depth)
    {
        for (Vector3 &vertice : quadVertices)
        {
            vertice[2] = depth;
        }
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(quadVertices[0]) * quadVertices.size(),
                        quadVertices.data());
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    void BlitSampleStencilToDefault(GLsizei samples)
    {
        GLsizei w = 3, h = 2;
        GLint stencilValue = 1;
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

        GLRenderbuffer colorbuf;
        glBindRenderbuffer(GL_RENDERBUFFER, colorbuf);
        if (samples != 0)
        {
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, w, h);
        }
        else
        {
            glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
        }

        GLRenderbuffer depthstencilbuf;
        glBindRenderbuffer(GL_RENDERBUFFER, depthstencilbuf);
        if (samples != 0)
        {
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_DEPTH24_STENCIL8, w, h);
        }
        else
        {
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
        }

        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colorbuf);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                                  depthstencilbuf);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                                  depthstencilbuf);
        glCheckFramebufferStatus(GL_FRAMEBUFFER);

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        glFlush();

        // Clear the stencil of each pixel to a different value.
        glEnable(GL_STENCIL_TEST);
        glEnable(GL_SCISSOR_TEST);
        glViewport(0, 0, w, h);
        for (GLsizei y = 0; y < h; y++)
        {
            for (GLsizei x = 0; x < w; x++)
            {
                glScissor(x, y, 1, 1);
                glClearStencil(stencilValue);
                glClear(GL_STENCIL_BUFFER_BIT);
                stencilValue += 1;
            }
        }
        glDisable(GL_SCISSOR_TEST);

        // Blit stencil buffer to default framebuffer.
        GLenum attachments1[] = {GL_COLOR_ATTACHMENT0};
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, attachments1);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                          GL_NEAREST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);

        // Disable stencil and draw full_screen green color.
        ANGLE_GL_PROGRAM(drawGreen, essl3_shaders::vs::Simple(), essl3_shaders::fs::Green());
        glDisable(GL_STENCIL_TEST);
        drawQuad(drawGreen, essl3_shaders::PositionAttrib(), 0.5f);

        // Get the stencil through drawQuad.
        // If the blit finished successfully, the stencil test should all pass.
        ANGLE_GL_PROGRAM(drawColor, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
        GLint colorUniformLocation =
            glGetUniformLocation(drawColor, angle::essl1_shaders::ColorUniform());
        ASSERT_NE(colorUniformLocation, -1);
        glUseProgram(drawColor);
        glEnable(GL_STENCIL_TEST);
        for (GLsizei i = 1; i <= 6; i++)
        {
            glStencilFunc(GL_EQUAL, i, 255);
            glUniform4f(colorUniformLocation, i * 1.0f / 255, 0.0f, 0.0f, 1.0f);
            drawQuad(drawColor, essl1_shaders::PositionAttrib(), 1.0f);
            ASSERT_GL_NO_ERROR();
        }

        // Check the result.
        std::vector<GLColor> pixels(w * h);
        GLuint color_ref = 1;
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        for (GLsizei y = 0; y < h; y++)
        {
            for (GLsizei x = 0; x < w; x++)
            {
                const int curPos = y * w + x;
                EXPECT_COLOR_NEAR(GLColor(color_ref, 0, 0, 255), pixels[curPos], 1);
                color_ref += 1;
            }
        }
    }
};

class BlitFramebufferTestES31 : public BlitFramebufferTest
{};

// Tests resolving a multisample depth buffer.
TEST_P(BlitFramebufferTest, MultisampleDepth)
{
    GLRenderbuffer renderbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuf);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 2, GL_DEPTH_COMPONENT24, 256, 256);

    GLFramebuffer framebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, renderbuf);

    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glClearDepthf(0.5f);
    glClear(GL_DEPTH_BUFFER_BIT);

    GLRenderbuffer destRenderbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, destRenderbuf);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 256, 256);

    GLFramebuffer resolved;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolved);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                              destRenderbuf);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    glBlitFramebuffer(0, 0, 256, 256, 0, 0, 256, 256, GL_DEPTH_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_FRAMEBUFFER, resolved);

    // Immediately destroy the framebuffer and the associated textures for additional cleanup
    // ordering testing.
    framebuffer.reset();
    renderbuf.reset();

    GLTexture colorbuf;
    glBindTexture(GL_TEXTURE_2D, colorbuf);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 256, 256);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorbuf, 0);

    ASSERT_GL_NO_ERROR();

    // Clear to green
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    // Make sure resulting depth is near 0.5f.
    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    glEnable(GL_DEPTH_TEST);
    glDepthMask(false);
    glDepthFunc(GL_LESS);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), -0.01f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(255, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(0, 255, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(255, 255, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(127, 127, GLColor::red);

    ANGLE_GL_PROGRAM(drawBlue, essl3_shaders::vs::Simple(), essl3_shaders::fs::Blue());
    glEnable(GL_DEPTH_TEST);
    glDepthMask(false);
    glDepthFunc(GL_GREATER);
    drawQuad(drawBlue, essl3_shaders::PositionAttrib(), 0.01f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(255, 0, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(0, 255, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(255, 255, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(127, 127, GLColor::blue);

    ASSERT_GL_NO_ERROR();
}

// Blit stencil buffer to default framebuffer with prerotaion.
TEST_P(BlitFramebufferTest, BlitStencilToDefault)
{
    BlitSampleStencilToDefault(0);
}

// Blit multisample stencil buffer to default framebuffer with prerotaion.
TEST_P(BlitFramebufferTest, BlitMultisampleStencilToDefault)
{
    BlitSampleStencilToDefault(4);
}

// Test blit multisampled framebuffer to MRT framebuffer
TEST_P(BlitFramebufferTest, BlitMultisampledFramebufferToMRT)
{
    // https://issues.angleproject.org/issues/361369302

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    // Prepare multisampled framebuffer to blit from.
    GLRenderbuffer multiSampleColorbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, multiSampleColorbuf);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, getWindowWidth(),
                                     getWindowHeight());

    GLFramebuffer multiSampleFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, multiSampleFramebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                              multiSampleColorbuf);
    glCheckFramebufferStatus(GL_FRAMEBUFFER);

    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.8f);
    EXPECT_GL_NO_ERROR();

    // Prepare mrt framebuffer with two attachments to blit to.
    GLFramebuffer MRTFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, MRTFBO);
    GLTexture MRTColorBuffer0;
    GLTexture MRTColorBuffer1;
    glBindTexture(GL_TEXTURE_2D, MRTColorBuffer0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, getWindowWidth(), getWindowHeight(), 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, MRTColorBuffer0, 0);
    glBindTexture(GL_TEXTURE_2D, MRTColorBuffer1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, getWindowWidth(), getWindowHeight(), 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, MRTColorBuffer1, 0);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, multiSampleFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, MRTFBO);

    glReadBuffer(GL_COLOR_ATTACHMENT0);
    GLenum drawBuffers[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, drawBuffers);

    glBlitFramebuffer(0, 0, getWindowWidth(), getWindowHeight(), 0, 0, getWindowWidth(),
                      getWindowHeight(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    // Check results
    glBindFramebuffer(GL_FRAMEBUFFER, MRTFBO);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::red);

    glReadBuffer(GL_COLOR_ATTACHMENT1);
    EXPECT_PIXEL_RECT_EQ(0, 0, getWindowWidth(), getWindowHeight(), GLColor::red);
}

// Tests clearing a multisampled depth buffer.
TEST_P(BlitFramebufferTest, MultisampleDepthClear)
{
    // http://anglebug.com/40096654
    ANGLE_SKIP_TEST_IF(IsAndroid() && IsOpenGLES());

    GLRenderbuffer depthMS;
    glBindRenderbuffer(GL_RENDERBUFFER, depthMS);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 2, GL_DEPTH_COMPONENT24, 256, 256);

    GLRenderbuffer colorMS;
    glBindRenderbuffer(GL_RENDERBUFFER, colorMS);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 2, GL_RGBA8, 256, 256);

    GLRenderbuffer colorResolved;
    glBindRenderbuffer(GL_RENDERBUFFER, colorResolved);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 256, 256);

    GLFramebuffer framebufferMS;
    glBindFramebuffer(GL_FRAMEBUFFER, framebufferMS);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthMS);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colorMS);

    // Clear depth buffer to 0.5 and color to green.
    glClearDepthf(0.5f);
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT);

    glFlush();

    // Draw red into the multisampled color buffer.
    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_EQUAL);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.0f);

    // Resolve the color buffer to make sure the above draw worked correctly, which in turn implies
    // that the multisampled depth clear worked.
    GLFramebuffer framebufferResolved;
    glBindFramebuffer(GL_FRAMEBUFFER, framebufferResolved);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colorResolved);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebufferMS);
    glBlitFramebuffer(0, 0, 256, 256, 0, 0, 256, 256, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_FRAMEBUFFER, framebufferResolved);

    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(255, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(0, 255, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(255, 255, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(127, 127, GLColor::red);

    ASSERT_GL_NO_ERROR();
}

// Tests clearing a multisampled depth buffer with a glFenceSync in between.
TEST_P(BlitFramebufferTest, MultisampleDepthClearWithFenceSync)
{
    // http://anglebug.com/40096654
    ANGLE_SKIP_TEST_IF(IsAndroid() && IsOpenGLES());

    GLRenderbuffer depthMS;
    glBindRenderbuffer(GL_RENDERBUFFER, depthMS);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 2, GL_DEPTH_COMPONENT24, 256, 256);

    GLRenderbuffer colorMS;
    glBindRenderbuffer(GL_RENDERBUFFER, colorMS);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 2, GL_RGBA8, 256, 256);

    GLRenderbuffer colorResolved;
    glBindRenderbuffer(GL_RENDERBUFFER, colorResolved);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 256, 256);

    GLFramebuffer framebufferMS;
    glBindFramebuffer(GL_FRAMEBUFFER, framebufferMS);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthMS);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colorMS);

    // Clear depth buffer to 0.5 and color to green.
    glClearDepthf(0.5f);
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT);

    glFlush();

    // Draw red into the multisampled color buffer.
    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_EQUAL);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.0f);

    // This should trigger a deferred renderPass end
    GLsync sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    EXPECT_GL_NO_ERROR();

    // Resolve the color buffer to make sure the above draw worked correctly, which in turn implies
    // that the multisampled depth clear worked.
    GLFramebuffer framebufferResolved;
    glBindFramebuffer(GL_FRAMEBUFFER, framebufferResolved);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colorResolved);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebufferMS);
    glBlitFramebuffer(0, 0, 256, 256, 0, 0, 256, 256, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_FRAMEBUFFER, framebufferResolved);

    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(255, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(0, 255, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(255, 255, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(127, 127, GLColor::red);

    glClientWaitSync(sync, GL_SYNC_FLUSH_COMMANDS_BIT, GL_TIMEOUT_IGNORED);
    ASSERT_GL_NO_ERROR();
}

// Test resolving a multisampled stencil buffer.
TEST_P(BlitFramebufferTest, MultisampleStencil)
{
    GLRenderbuffer renderbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuf);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 2, GL_STENCIL_INDEX8, 256, 256);

    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());

    GLFramebuffer framebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, renderbuf);

    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // fill the stencil buffer with 0x1
    glStencilFunc(GL_ALWAYS, 0x1, 0xFF);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    glEnable(GL_STENCIL_TEST);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);

    GLTexture destColorbuf;
    glBindTexture(GL_TEXTURE_2D, destColorbuf);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 256, 256);

    GLRenderbuffer destRenderbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, destRenderbuf);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, 256, 256);

    GLFramebuffer resolved;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolved);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destColorbuf,
                           0);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              destRenderbuf);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    glBlitFramebuffer(0, 0, 256, 256, 0, 0, 256, 256, GL_STENCIL_BUFFER_BIT, GL_NEAREST);

    // Immediately destroy the framebuffer and the associated textures for additional cleanup
    // ordering testing.
    framebuffer.reset();
    renderbuf.reset();

    glBindFramebuffer(GL_FRAMEBUFFER, resolved);

    ASSERT_GL_NO_ERROR();

    // Clear to green
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    // Draw red if the stencil is 0x1, which should be true after the resolve.
    glStencilFunc(GL_EQUAL, 0x1, 0xFF);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    ASSERT_GL_NO_ERROR();
}

// Test resolving a multisampled stencil buffer with scissor.
TEST_P(BlitFramebufferTest, ScissoredMultisampleStencil)
{
    constexpr GLuint kSize = 256;

    // Create the resolve framebuffer.
    GLTexture destColorbuf;
    glBindTexture(GL_TEXTURE_2D, destColorbuf);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kSize, kSize);

    GLRenderbuffer destRenderbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, destRenderbuf);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, kSize, kSize);

    GLFramebuffer resolved;
    glBindFramebuffer(GL_FRAMEBUFFER, resolved);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destColorbuf,
                           0);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              destRenderbuf);

    // Clear the resolved buffer with gray and 0x10 stencil.
    GLColor gray(127, 127, 127, 255);
    glClearStencil(0x10);
    glClearColor(0.499f, 0.499f, 0.499f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    EXPECT_PIXEL_COLOR_EQ(0, 0, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize / 2, kSize / 2, gray);

    // Create the multisampled framebuffer.
    GLRenderbuffer renderbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuf);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 2, GL_STENCIL_INDEX8, kSize, kSize);

    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    ANGLE_GL_PROGRAM(drawGreen, essl3_shaders::vs::Simple(), essl3_shaders::fs::Green());
    ANGLE_GL_PROGRAM(drawBlue, essl3_shaders::vs::Simple(), essl3_shaders::fs::Blue());

    GLFramebuffer framebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, renderbuf);

    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // Fill the stencil buffer with 0x1.
    glClearStencil(0x1);
    glClear(GL_STENCIL_BUFFER_BIT);

    // Fill a smaller region of the buffer with 0x2.
    glEnable(GL_SCISSOR_TEST);
    glEnable(GL_STENCIL_TEST);
    glScissor(kSize / 4, kSize / 4, kSize / 2, kSize / 2);
    glStencilFunc(GL_ALWAYS, 0x2, 0xFF);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);

    // Blit into the resolved framebuffer (with scissor still enabled).
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolved);
    glBlitFramebuffer(0, 0, kSize, kSize, 0, 0, kSize, kSize, GL_STENCIL_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_FRAMEBUFFER, resolved);

    ASSERT_GL_NO_ERROR();

    // Draw blue if the stencil is 0x1, which should never be true.
    glDisable(GL_SCISSOR_TEST);
    glStencilMask(0);
    glStencilFunc(GL_EQUAL, 0x1, 0xFF);
    drawQuad(drawBlue, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, 0, gray);
    EXPECT_PIXEL_COLOR_EQ(0, kSize - 1, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, kSize - 1, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize / 2, kSize / 2, gray);

    // Draw red if the stencil is 0x2, which should be true in the middle after the blit/resolve.
    glStencilFunc(GL_EQUAL, 0x2, 0xFF);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, 0, gray);
    EXPECT_PIXEL_COLOR_EQ(0, kSize - 1, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, kSize - 1, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize / 2, kSize / 2, GLColor::red);

    // Draw green if the stencil is 0x10, which should be left untouched in the outer regions.
    glStencilFunc(GL_EQUAL, 0x10, 0xFF);
    drawQuad(drawGreen, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, 0, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(0, kSize - 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, kSize - 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kSize / 2, kSize / 2, GLColor::red);

    ASSERT_GL_NO_ERROR();
}

// Test blitting from a texture with non-zero base.  The blit is non-stretching and between
// identical formats so that the path that uses vkCmdBlitImage is taken.
TEST_P(BlitFramebufferTest, NonZeroBaseSource)
{
    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());

    // Create a framebuffer for source data.  It usea a non-zero base.
    GLTexture srcColor;
    glBindTexture(GL_TEXTURE_2D, srcColor);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);

    GLFramebuffer srcFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, srcColor, 1);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // fill the color buffer with red.
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);

    // Create a framebuffer for blit destination.
    GLTexture dstColor;
    glBindTexture(GL_TEXTURE_2D, dstColor);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    GLFramebuffer dstFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstColor, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // Blit.  Note: no stretching is done so that vkCmdBlitImage can be used.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
    glBlitFramebuffer(0, 0, 256, 256, 0, 0, 256, 256, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);

    ASSERT_GL_NO_ERROR();

    // Make sure the blit is done.
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    ASSERT_GL_NO_ERROR();
}

// Test blitting to a texture with non-zero base.  The blit is non-stretching and between
// identical formats so that the path that uses vkCmdBlitImage is taken.
TEST_P(BlitFramebufferTest, NonZeroBaseDestination)
{
    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());

    // Create a framebuffer for source data.  It usea a non-zero base.
    GLTexture srcColor;
    glBindTexture(GL_TEXTURE_2D, srcColor);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    GLFramebuffer srcFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, srcColor, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // fill the color buffer with red.
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);

    // Create a framebuffer for blit destination.
    GLTexture dstColor;
    glBindTexture(GL_TEXTURE_2D, dstColor);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);

    GLFramebuffer dstFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstColor, 1);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // Blit.  Note: no stretching is done so that vkCmdBlitImage can be used.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
    glBlitFramebuffer(0, 0, 256, 256, 0, 0, 256, 256, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);

    ASSERT_GL_NO_ERROR();

    // Make sure the blit is done.
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    ASSERT_GL_NO_ERROR();
}

// Test blitting from a stencil buffer with non-zero base.
TEST_P(BlitFramebufferTest, NonZeroBaseSourceStencil)
{
    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());

    // Create a framebuffer with an attachment that has non-zero base
    GLTexture stencilTexture;
    glBindTexture(GL_TEXTURE_2D, stencilTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, 256, 256, 0, GL_DEPTH_STENCIL,
                 GL_UNSIGNED_INT_24_8, nullptr);
    glTexImage2D(GL_TEXTURE_2D, 1, GL_DEPTH24_STENCIL8, 256, 256, 0, GL_DEPTH_STENCIL,
                 GL_UNSIGNED_INT_24_8, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);

    GLFramebuffer srcFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, stencilTexture, 1);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // fill the stencil buffer with 0x1
    glStencilFunc(GL_ALWAYS, 0x1, 0xFF);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    glEnable(GL_STENCIL_TEST);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);

    // Create a framebuffer with an attachment that has non-zero base
    GLTexture colorTexture;
    glBindTexture(GL_TEXTURE_2D, colorTexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 256, 256);

    GLRenderbuffer renderbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuf);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 256, 256);

    GLFramebuffer dstFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, renderbuf);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // Blit stencil.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
    glBlitFramebuffer(0, 0, 256, 256, 0, 0, 256, 256, GL_STENCIL_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);

    ASSERT_GL_NO_ERROR();

    // Clear to green
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    // Draw red if the stencil is 0x1, which should be true after the blit.
    glStencilFunc(GL_EQUAL, 0x1, 0xFF);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    ASSERT_GL_NO_ERROR();
}

// Test blitting to a stencil buffer with non-zero base.
TEST_P(BlitFramebufferTest, NonZeroBaseDestinationStencil)
{
    // http://anglebug.com/42263576
    ANGLE_SKIP_TEST_IF(IsOpenGL() && IsIntel() && IsWindows());

    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());

    // Create a framebuffer for source data.
    GLRenderbuffer renderbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuf);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 256, 256);

    GLFramebuffer srcFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFramebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, renderbuf);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // fill the stencil buffer with 0x1
    glStencilFunc(GL_ALWAYS, 0x1, 0xFF);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    glEnable(GL_STENCIL_TEST);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);

    // Create a framebuffer with an attachment that has non-zero base
    GLTexture colorTexture;
    glBindTexture(GL_TEXTURE_2D, colorTexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 256, 256);

    GLTexture stencilTexture;
    glBindTexture(GL_TEXTURE_2D, stencilTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, 256, 256, 0, GL_DEPTH_STENCIL,
                 GL_UNSIGNED_INT_24_8, nullptr);
    glTexImage2D(GL_TEXTURE_2D, 1, GL_DEPTH24_STENCIL8, 256, 256, 0, GL_DEPTH_STENCIL,
                 GL_UNSIGNED_INT_24_8, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);

    GLFramebuffer dstFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, stencilTexture, 1);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // Blit stencil.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
    glBlitFramebuffer(0, 0, 256, 256, 0, 0, 256, 256, GL_STENCIL_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);

    ASSERT_GL_NO_ERROR();

    // Clear to green
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    // Draw red if the stencil is 0x1, which should be true after the blit.
    glStencilFunc(GL_EQUAL, 0x1, 0xFF);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    ASSERT_GL_NO_ERROR();
}

// Test blitting to a stencil buffer with non-zero base.  Exercises the compute path in the Vulkan
// backend if stencil export is not supported.  The blit is not 1-to-1 for this path to be taken.
TEST_P(BlitFramebufferTest, NonZeroBaseDestinationStencilStretch)
{
    // http://anglebug.com/40644750
    ANGLE_SKIP_TEST_IF(IsOpenGL() && IsIntel() && IsWindows());

    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());

    // Create a framebuffer for source data.
    GLRenderbuffer renderbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuf);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 256, 256);

    GLFramebuffer srcFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFramebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, renderbuf);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // fill the stencil buffer with 0x1
    glStencilFunc(GL_ALWAYS, 0x1, 0xFF);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    glEnable(GL_STENCIL_TEST);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);

    // Create a framebuffer with an attachment that has non-zero base
    GLTexture colorTexture;
    glBindTexture(GL_TEXTURE_2D, colorTexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 256, 256);

    GLTexture stencilTexture;
    glBindTexture(GL_TEXTURE_2D, stencilTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, 256, 256, 0, GL_DEPTH_STENCIL,
                 GL_UNSIGNED_INT_24_8, nullptr);
    glTexImage2D(GL_TEXTURE_2D, 1, GL_DEPTH24_STENCIL8, 256, 256, 0, GL_DEPTH_STENCIL,
                 GL_UNSIGNED_INT_24_8, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);

    GLFramebuffer dstFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, stencilTexture, 1);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // Blit stencil.  Note: stretch is intentional so vkCmdBlitImage cannot be used in the Vulkan
    // backend.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
    glBlitFramebuffer(0, 0, 256, 256, -256, -256, 512, 512, GL_STENCIL_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);

    ASSERT_GL_NO_ERROR();

    // Clear to green
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);

    // Draw red if the stencil is 0x1, which should be true after the blit.
    glStencilFunc(GL_EQUAL, 0x1, 0xFF);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);

    ASSERT_GL_NO_ERROR();
}

// Blit an SRGB framebuffer and scale it.
TEST_P(BlitFramebufferTest, BlitSRGBToRGBAndScale)
{
    constexpr const GLsizei kWidth  = 256;
    constexpr const GLsizei kHeight = 256;

    GLRenderbuffer sourceRBO, targetRBO;
    GLFramebuffer sourceFBO, targetFBO;
    initColorFBOWithCheckerPattern(&sourceFBO, &sourceRBO, GL_SRGB8_ALPHA8, kWidth * 2,
                                   kHeight * 2);
    initColorFBO(&targetFBO, &targetRBO, GL_RGBA8, kWidth, kHeight);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);

    glViewport(0, 0, kWidth, kHeight);

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Scale down without flipping.
    glBlitFramebuffer(0, 0, kWidth * 2, kHeight * 2, 0, 0, kWidth, kHeight, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);

    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, kHeight / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, 3 * kHeight / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, kHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, 3 * kHeight / 4, GLColor::yellow);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Scale down and flip in the X direction.
    glBlitFramebuffer(0, 0, kWidth * 2, kHeight * 2, kWidth, 0, 0, kHeight, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);

    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, kHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, 3 * kHeight / 4, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, kHeight / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, 3 * kHeight / 4, GLColor::green);
}

// Blit stencil, with scissor and scale it.
TEST_P(BlitFramebufferTest, BlitStencilScissoredScaled)
{
    constexpr GLint kSize = 256;

    // Create the destination framebuffer.
    GLTexture destColorbuf;
    glBindTexture(GL_TEXTURE_2D, destColorbuf);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kSize, kSize);

    GLRenderbuffer destRenderbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, destRenderbuf);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, kSize, kSize);

    GLFramebuffer destFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, destFBO);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destColorbuf,
                           0);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              destRenderbuf);

    // Clear the destination buffer with gray and 0x10 stencil.
    GLColor gray(127, 127, 127, 255);
    glClearStencil(0x10);
    glClearColor(0.499f, 0.499f, 0.499f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    EXPECT_PIXEL_COLOR_EQ(0, 0, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize / 2, kSize / 2, gray);

    // Create the source framebuffer.
    GLRenderbuffer renderbuf;
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuf);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, kSize, kSize);

    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    ANGLE_GL_PROGRAM(drawGreen, essl3_shaders::vs::Simple(), essl3_shaders::fs::Green());
    ANGLE_GL_PROGRAM(drawBlue, essl3_shaders::vs::Simple(), essl3_shaders::fs::Blue());

    GLFramebuffer sourceFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, sourceFBO);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, renderbuf);

    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // Fill the stencil buffer with 0x1.
    glClearStencil(0x1);
    glClear(GL_STENCIL_BUFFER_BIT);

    // Fill a smaller region of the buffer with 0x2.
    glEnable(GL_SCISSOR_TEST);
    glEnable(GL_STENCIL_TEST);
    glScissor(kSize / 4, kSize / 4, kSize / 2, kSize / 2);
    glStencilFunc(GL_ALWAYS, 0x2, 0xFF);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);

    // Blit and scale down into the destination framebuffer (with scissor still enabled).
    //
    // Source looks like this:
    //
    //     +----|----|----|----+
    //     |                   |
    //     |       0x1         |
    //     -    +---------+    -
    //     |    |         |    |
    //     |    |         |    |
    //     -    |   0x2   |    -
    //     |    |         |    |
    //     |    |         |    |
    //     -    +---------+    -
    //     |                   |
    //     |                   |
    //     +----|----|----|----+
    //
    // We want the destination to look like this:
    //
    //     +----|----|----|----+
    //     |                   |
    //     |       0x10        |
    //     -    +---------+    -
    //     |    |  0x1    |    |
    //     |    |  +------+    |
    //     -    |  |      |    -
    //     |    |  | 0x2  |    |
    //     |    |  |      |    |
    //     -    +--+------+    -
    //     |                   |
    //     |                   |
    //     +----|----|----|----+
    //
    // The corresponding blit would be: (0, 0, 3/4, 3/4) -> (1/4, 1/4, 3/4, 3/4).  For testing, we
    // would like to avoid having the destination area and scissor to match.  Using destination
    // area as (0, 0, 1, 1), and keeping the same scaling, the source area should be
    // (-3/8, -3/8, 9/8, 9/8).
    //
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, destFBO);
    constexpr GLint kBlitSrc[2] = {-3 * kSize / 8, 9 * kSize / 8};
    glBlitFramebuffer(kBlitSrc[0], kBlitSrc[0], kBlitSrc[1], kBlitSrc[1], 0, 0, kSize, kSize,
                      GL_STENCIL_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_FRAMEBUFFER, destFBO);

    ASSERT_GL_NO_ERROR();

    // Draw blue if the stencil is 0x1, which should be true only in the top and left of the inner
    // square.
    glDisable(GL_SCISSOR_TEST);
    glStencilMask(0);
    glStencilFunc(GL_EQUAL, 0x1, 0xFF);
    drawQuad(drawBlue, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, 0, gray);
    EXPECT_PIXEL_COLOR_EQ(0, kSize - 1, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, kSize - 1, gray);

    EXPECT_PIXEL_COLOR_EQ(kSize / 4, kSize / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kSize / 4, 3 * kSize / 4 - 1, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * kSize / 4 - 1, kSize / 4, GLColor::blue);

    EXPECT_PIXEL_COLOR_EQ(kSize / 2, kSize / 2, gray);
    EXPECT_PIXEL_COLOR_EQ(3 * kSize / 4 - 1, 3 * kSize / 4 - 1, gray);

    // Draw red if the stencil is 0x2, which should be true in the bottom/right of the middle
    // square after the blit.
    glStencilFunc(GL_EQUAL, 0x2, 0xFF);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, 0, gray);
    EXPECT_PIXEL_COLOR_EQ(0, kSize - 1, gray);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, kSize - 1, gray);

    EXPECT_PIXEL_COLOR_EQ(kSize / 4, kSize / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kSize / 4, 3 * kSize / 4 - 1, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * kSize / 4 - 1, kSize / 4, GLColor::blue);

    EXPECT_PIXEL_COLOR_EQ(kSize / 2, kSize / 2, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(3 * kSize / 4 - 1, 3 * kSize / 4 - 1, GLColor::red);

    // Draw green if the stencil is 0x10, which should be left untouched in the outer regions.
    glStencilFunc(GL_EQUAL, 0x10, 0xFF);
    drawQuad(drawGreen, essl3_shaders::PositionAttrib(), 0.5f);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, 0, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(0, kSize - 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kSize - 1, kSize - 1, GLColor::green);

    EXPECT_PIXEL_COLOR_EQ(kSize / 4, kSize / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kSize / 4, 3 * kSize / 4 - 1, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * kSize / 4 - 1, kSize / 4, GLColor::blue);

    EXPECT_PIXEL_COLOR_EQ(kSize / 2, kSize / 2, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(3 * kSize / 4 - 1, 3 * kSize / 4 - 1, GLColor::red);

    ASSERT_GL_NO_ERROR();
}

// Blit a subregion of an SRGB framebuffer to an RGB framebuffer.
TEST_P(BlitFramebufferTest, PartialBlitSRGBToRGB)
{
    constexpr const GLsizei kWidth  = 256;
    constexpr const GLsizei kHeight = 256;

    GLRenderbuffer sourceRBO, targetRBO;
    GLFramebuffer sourceFBO, targetFBO;
    initColorFBOWithCheckerPattern(&sourceFBO, &sourceRBO, GL_SRGB8_ALPHA8, kWidth * 2,
                                   kHeight * 2);
    initColorFBO(&targetFBO, &targetRBO, GL_RGBA8, kWidth, kHeight);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);

    glViewport(0, 0, kWidth, kHeight);

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Blit a part of the source FBO without flipping.
    glBlitFramebuffer(kWidth, kHeight, kWidth * 2, kHeight * 2, 0, 0, kWidth, kHeight,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);

    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, kHeight / 4, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, 3 * kHeight / 4, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, kHeight / 4, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, 3 * kHeight / 4, GLColor::yellow);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Blit a part of the source FBO and flip in the X direction.
    glBlitFramebuffer(kWidth * 2, 0, kWidth, kHeight, kWidth, 0, 0, kHeight, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);

    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, kHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, 3 * kHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, kHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, 3 * kHeight / 4, GLColor::blue);
}

// Blit an SRGB framebuffer with an oversized source area (parts outside the source area should be
// clipped out).
TEST_P(BlitFramebufferTest, BlitSRGBToRGBOversizedSourceArea)
{
    constexpr const GLsizei kWidth  = 256;
    constexpr const GLsizei kHeight = 256;

    GLRenderbuffer sourceRBO, targetRBO;
    GLFramebuffer sourceFBO, targetFBO;
    initColorFBOWithCheckerPattern(&sourceFBO, &sourceRBO, GL_SRGB8_ALPHA8, kWidth, kHeight);
    initColorFBO(&targetFBO, &targetRBO, GL_RGBA8, kWidth, kHeight);

    EXPECT_GL_NO_ERROR();

    glViewport(0, 0, kWidth, kHeight);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);

    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Blit so that the source area gets placed at the center of the target FBO.
    // The width of the source area is 1/4 of the width of the target FBO.
    glBlitFramebuffer(-3 * kWidth / 2, -3 * kHeight / 2, 5 * kWidth / 2, 5 * kHeight / 2, 0, 0,
                      kWidth, kHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);

    // Source FBO colors can be found in the middle of the target FBO.
    EXPECT_PIXEL_COLOR_EQ(7 * kWidth / 16, 7 * kHeight / 16, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(7 * kWidth / 16, 9 * kHeight / 16, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(9 * kWidth / 16, 7 * kHeight / 16, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(9 * kWidth / 16, 9 * kHeight / 16, GLColor::yellow);

    // Clear color should remain around the edges of the target FBO (WebGL 2.0 spec explicitly
    // requires this and ANGLE is expected to follow that).
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, kHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, 3 * kHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, kHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, 3 * kHeight / 4, GLColor::blue);
}

// Blit an SRGB framebuffer with an oversized dest area (even though the result is clipped, it
// should be scaled as if the whole dest area was used).
TEST_P(BlitFramebufferTest, BlitSRGBToRGBOversizedDestArea)
{
    constexpr const GLsizei kWidth  = 256;
    constexpr const GLsizei kHeight = 256;

    GLRenderbuffer sourceRBO, targetRBO;
    GLFramebuffer sourceFBO, targetFBO;
    initColorFBOWithCheckerPattern(&sourceFBO, &sourceRBO, GL_SRGB8_ALPHA8, kWidth, kHeight);
    initColorFBO(&targetFBO, &targetRBO, GL_RGBA8, kWidth, kHeight);

    EXPECT_GL_NO_ERROR();

    glViewport(0, 0, kWidth, kHeight);

    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Dest is oversized but centered the same as source
    glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);

    glBlitFramebuffer(0, 0, kWidth, kHeight, -kWidth / 2, -kHeight / 2, 3 * kWidth / 2,
                      3 * kHeight / 2, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);

    // Expected result:
    //
    //     +-------+-------+
    //     |       |       |
    //     |   R   |   B   |
    //     |       |       |
    //     +-------+-------+
    //     |       |       |
    //     |   G   |   Y   |
    //     |       |       |
    //     +-------+-------+
    //
    EXPECT_PIXEL_COLOR_EQ(1, 1, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, kHeight / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 2 - 1, kHeight / 2 - 1, GLColor::red);

    EXPECT_PIXEL_COLOR_EQ(1, kWidth - 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, 3 * kHeight / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 2 - 1, kHeight / 2 + 1, GLColor::green);

    EXPECT_PIXEL_COLOR_EQ(kWidth - 1, 1, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, kHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 2 + 1, kHeight / 2 - 1, GLColor::blue);

    EXPECT_PIXEL_COLOR_EQ(kWidth - 1, kHeight - 1, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, 3 * kHeight / 4, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 2 + 1, kHeight / 2 + 1, GLColor::yellow);

    // Dest is oversized in the negative direction
    glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);

    glBlitFramebuffer(0, 0, kWidth, kHeight, -kWidth / 2, -kHeight / 2, kWidth, kHeight,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);

    // Expected result:
    //
    //     Width / 4
    //         |
    //         V
    //     +---+-----------+
    //     | R |     B     |
    //     +---+-----------+ <- Height / 4
    //     |   |           |
    //     |   |           |
    //     | G |     Y     |
    //     |   |           |
    //     |   |           |
    //     +---+-----------+
    //
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(0, kHeight / 4 - 1, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4 - 1, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4 - 1, kHeight / 4 - 1, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 8, kHeight / 8, GLColor::red);

    EXPECT_PIXEL_COLOR_EQ(0, kHeight / 4 + 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(0, kHeight - 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4 - 1, kHeight / 4 + 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4 - 1, kHeight - 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 8, kHeight / 2, GLColor::green);

    EXPECT_PIXEL_COLOR_EQ(kWidth / 4 + 1, 0, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4 + 1, kHeight / 4 - 1, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kWidth - 1, 0, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kWidth - 1, kHeight / 4 - 1, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 2, kHeight / 8, GLColor::blue);

    EXPECT_PIXEL_COLOR_EQ(kWidth / 4 + 1, kHeight / 4 + 1, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4 + 1, kHeight - 1, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(kWidth - 1, kHeight / 4 + 1, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(kWidth - 1, kHeight - 1, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 2, kHeight / 2, GLColor::yellow);

    // Dest is oversized in the positive direction
    glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);

    glBlitFramebuffer(0, 0, kWidth, kHeight, 0, 0, 3 * kWidth / 2, 3 * kHeight / 2,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);

    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);

    // Expected result:
    //
    //           3 * Width / 4
    //                 |
    //                 V
    //     +-----------+---+
    //     |           |   |
    //     |           |   |
    //     |     R     | B |
    //     |           |   |
    //     |           |   |
    //     +-----------+---+ <- 3 * Height / 4
    //     |     G     | Y |
    //     +-----------+---+
    //
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(0, 3 * kHeight / 4 - 1, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4 - 1, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4 - 1, 3 * kHeight / 4 - 1, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 2, kHeight / 2, GLColor::red);

    EXPECT_PIXEL_COLOR_EQ(0, 3 * kHeight / 4 + 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(0, kHeight - 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4 - 1, 3 * kHeight / 4 + 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4 - 1, kHeight - 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 2, 7 * kHeight / 8, GLColor::green);

    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4 + 1, 0, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4 + 1, 3 * kHeight / 4 - 1, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kWidth - 1, 0, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(kWidth - 1, 3 * kHeight / 4 - 1, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(7 * kWidth / 8, kHeight / 2, GLColor::blue);

    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4 + 1, 3 * kHeight / 4 + 1, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4 + 1, kHeight - 1, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(kWidth - 1, 3 * kHeight / 4 + 1, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(kWidth - 1, kHeight - 1, GLColor::yellow);
    EXPECT_PIXEL_COLOR_EQ(7 * kWidth / 8, 7 * kHeight / 8, GLColor::yellow);
}

// This test is to demonstrate a bug that when a program is created and used and then destroyed, we
// should not have a dangling PipelineHelper pointer in the context point to the already destroyed
// object.
TEST_P(BlitFramebufferTest, useAndDestroyProgramThenBlit)
{
    constexpr const GLsizei kWidth  = 256;
    constexpr const GLsizei kHeight = 256;

    GLRenderbuffer sourceRBO, targetRBO;
    GLFramebuffer sourceFBO, targetFBO;

    {
        initColorFBO(&sourceFBO, &sourceRBO, GL_SRGB8_ALPHA8, kWidth, kHeight);
        // checkerProgram will be created and destroyed in this code block
        ANGLE_GL_PROGRAM(checkerProgram, essl1_shaders::vs::Passthrough(),
                         essl1_shaders::fs::Checkered());
        glViewport(0, 0, kWidth, kHeight);
        glBindFramebuffer(GL_FRAMEBUFFER, sourceFBO);
        drawQuad(checkerProgram, essl1_shaders::PositionAttrib(), 0.5f);
        EXPECT_PIXEL_COLOR_EQ(1, 1, GLColor::red);
    }
    initColorFBO(&targetFBO, &targetRBO, GL_RGBA8, kWidth, kHeight);
    EXPECT_GL_NO_ERROR();

    glViewport(0, 0, kWidth, kHeight);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Blit call should not crash or assert
    glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);
    glBlitFramebuffer(0, 0, kWidth, kHeight, -kWidth / 2, -kHeight / 2, 3 * kWidth / 2,
                      3 * kHeight / 2, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_NO_ERROR();
}

// This test is to ensure the draw after blit without any state change works properly
TEST_P(BlitFramebufferTest, drawBlitAndDrawAgain)
{
    constexpr const GLsizei kWidth  = 256;
    constexpr const GLsizei kHeight = 256;

    GLRenderbuffer srcColorRB, srcDepthRB;
    GLFramebuffer srcFBO;

    ANGLE_GL_PROGRAM(drawRed, essl1_shaders::vs::Passthrough(), essl1_shaders::fs::Red());
    ANGLE_GL_PROGRAM(drawGreen, essl1_shaders::vs::Passthrough(), essl1_shaders::fs::Green());
    ANGLE_GL_PROGRAM(drawBlue, essl1_shaders::vs::Passthrough(), essl1_shaders::fs::Blue());

    // Initialize source FBO with red color and depth==0.8f
    initFBOWithProgramAndDepth(&srcFBO, &srcColorRB, GL_RGBA8, &srcDepthRB, GL_DEPTH24_STENCIL8_OES,
                               kWidth, kHeight, drawRed, 0.8f);
    EXPECT_PIXEL_COLOR_EQ(1, 1, GLColor::red);

    // Initialize destination FBO and initialize to green and depth==0.7
    initFBOWithProgramAndDepth(nullptr, nullptr, 0, nullptr, 0, kWidth, kHeight, drawGreen, 0.7f);
    EXPECT_PIXEL_COLOR_EQ(1, 1, GLColor::green);

    // Setup for draw-blit-draw use pattern
    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    std::array<Vector3, 6> quadVertices = GetQuadVertices();
    constexpr size_t kBufferSize        = sizeof(quadVertices[0]) * quadVertices.size();
    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, kBufferSize, nullptr, GL_STATIC_DRAW);
    glUseProgram(drawBlue);
    const GLint positionLocation = glGetAttribLocation(drawBlue, essl1_shaders::PositionAttrib());
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(positionLocation);

    // Draw with depth=0.75, should fail depth test
    drawWithDepthValue(quadVertices, 0.75f);
    // Now blit  depth buffer from source FBO to the right half of destination FBO, so left half has
    // depth 0.7f and right half has 0.8f
    glBlitFramebuffer(kWidth / 2, 0, kWidth, kHeight, kWidth / 2, 0, kWidth, kHeight,
                      GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    // Continue draw without state change and depth==0.75f, now it should pass depth test on right
    // half
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // Now verify dstFBO
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    EXPECT_PIXEL_COLOR_EQ(1, 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 2 + 1, 1, GLColor::blue);
    EXPECT_GL_NO_ERROR();
}

// This test is to ensure the scissored draw after blit without any state change works properly
TEST_P(BlitFramebufferTest, scissorDrawBlitAndDrawAgain)
{
    constexpr const GLsizei kWidth  = 256;
    constexpr const GLsizei kHeight = 256;

    GLRenderbuffer srcColorRB, srcDepthRB;
    GLFramebuffer srcFBO;

    ANGLE_GL_PROGRAM(drawRed, essl1_shaders::vs::Passthrough(), essl1_shaders::fs::Red());
    ANGLE_GL_PROGRAM(drawGreen, essl1_shaders::vs::Passthrough(), essl1_shaders::fs::Green());
    ANGLE_GL_PROGRAM(drawBlue, essl1_shaders::vs::Passthrough(), essl1_shaders::fs::Blue());

    // Initialize source FBO with red color and depth==0.8f
    initFBOWithProgramAndDepth(&srcFBO, &srcColorRB, GL_RGBA8, &srcDepthRB, GL_DEPTH24_STENCIL8_OES,
                               kWidth, kHeight, drawRed, 0.8f);
    EXPECT_PIXEL_COLOR_EQ(1, 1, GLColor::red);

    // Initialize destination FBO and initialize to green and depth==0.7
    initFBOWithProgramAndDepth(nullptr, nullptr, 0, nullptr, 0, kWidth, kHeight, drawGreen, 0.7f);
    EXPECT_PIXEL_COLOR_EQ(1, 1, GLColor::green);

    // Setup for draw-blit-draw use pattern
    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    std::array<Vector3, 6> quadVertices = GetQuadVertices();
    constexpr size_t kBufferSize        = sizeof(quadVertices[0]) * quadVertices.size();
    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, kBufferSize, nullptr, GL_STATIC_DRAW);
    glUseProgram(drawBlue);
    const GLint positionLocation = glGetAttribLocation(drawBlue, essl1_shaders::PositionAttrib());
    ASSERT_NE(-1, positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(positionLocation);

    // Scissored draw with depth=0.75, should fail depth test
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, kWidth, kHeight / 2);
    drawWithDepthValue(quadVertices, 0.75f);
    // Now blit  depth buffer from source FBO to the right half of destination FBO, so left half has
    // depth 0.7f and right half has 0.8f
    glBlitFramebuffer(kWidth / 2, 0, kWidth, kHeight, kWidth / 2, 0, kWidth, kHeight,
                      GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    // Continue draw without state change and depth==0.75f, now it should pass depth test on right
    // half
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // Now verify dstFBO
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    EXPECT_PIXEL_COLOR_EQ(1, 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 2 + 1, 1, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(1, kHeight - 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 2 + 1, kHeight - 1, GLColor::green);
    EXPECT_GL_NO_ERROR();
}

// Test blitFramebuffer size overflow checks. WebGL 2.0 spec section 5.41. We do validation for
// overflows also in non-WebGL mode to avoid triggering driver bugs.
TEST_P(BlitFramebufferTest, BlitFramebufferSizeOverflow)
{
    GLTexture textures[2];
    glBindTexture(GL_TEXTURE_2D, textures[0]);
    glTexStorage2D(GL_TEXTURE_2D, 3, GL_RGBA8, 4, 4);
    glBindTexture(GL_TEXTURE_2D, textures[1]);
    glTexStorage2D(GL_TEXTURE_2D, 3, GL_RGBA8, 4, 4);

    GLFramebuffer framebuffers[2];
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffers[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffers[1]);

    ASSERT_GL_NO_ERROR();

    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[0],
                           0);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1],
                           0);
    ASSERT_GL_NO_ERROR();

    // srcX
    glBlitFramebuffer(-1, 0, std::numeric_limits<GLint>::max(), 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
    glBlitFramebuffer(std::numeric_limits<GLint>::max(), 0, -1, 4, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);

    // srcY
    glBlitFramebuffer(0, -1, 4, std::numeric_limits<GLint>::max(), 0, 0, 4, 4, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
    glBlitFramebuffer(0, std::numeric_limits<GLint>::max(), 4, -1, 0, 0, 4, 4, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);

    // dstX
    glBlitFramebuffer(0, 0, 4, 4, -1, 0, std::numeric_limits<GLint>::max(), 4, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
    glBlitFramebuffer(0, 0, 4, 4, std::numeric_limits<GLint>::max(), 0, -1, 4, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);

    // dstY
    glBlitFramebuffer(0, 0, 4, 4, 0, -1, 4, std::numeric_limits<GLint>::max(), GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
    glBlitFramebuffer(0, 0, 4, 4, 0, std::numeric_limits<GLint>::max(), 4, -1, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
}

// Test blitFramebuffer size overflow checks. WebGL 2.0 spec section 5.41. Similar to above test,
// but this test more accurately duplicates the behavior of the WebGL test
// conformance2/rendering/blitframebuffer-size-overflow.html, which covers a few more edge cases.
TEST_P(BlitFramebufferTest, BlitFramebufferSizeOverflow2)
{
    GLTexture textures[2];
    glBindTexture(GL_TEXTURE_2D, textures[0]);
    glTexStorage2D(GL_TEXTURE_2D, 3, GL_RGBA8, 4, 4);
    glBindTexture(GL_TEXTURE_2D, textures[1]);
    glTexStorage2D(GL_TEXTURE_2D, 3, GL_RGBA8, 4, 4);

    GLFramebuffer framebuffers[2];
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffers[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffers[1]);

    ASSERT_GL_NO_ERROR();

    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[0],
                           0);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1],
                           0);
    ASSERT_GL_NO_ERROR();

    GLint width  = 8;
    GLint height = 8;

    GLTexture tex0;
    glBindTexture(GL_TEXTURE_2D, tex0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);

    GLFramebuffer fb0;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fb0);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex0, 0);

    GLTexture tex1;
    glBindTexture(GL_TEXTURE_2D, tex1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);

    GLFramebuffer fb1;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb1);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex1, 0);

    GLint max = std::numeric_limits<GLint>::max();
    // Using max 32-bit integer as blitFramebuffer parameter should succeed.
    glBlitFramebuffer(0, 0, max, max, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBlitFramebuffer(0, 0, width, height, 0, 0, max, max, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBlitFramebuffer(0, 0, max, max, 0, 0, max, max, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    // Using blitFramebuffer parameters where calculated width/height matches max 32-bit integer
    // should succeed
    glBlitFramebuffer(-1, -1, max - 1, max - 1, 0, 0, width, height, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    glBlitFramebuffer(0, 0, width, height, -1, -1, max - 1, max - 1, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    glBlitFramebuffer(-1, -1, max - 1, max - 1, -1, -1, max - 1, max - 1, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    // Using source width/height greater than max 32-bit integer should fail.
    glBlitFramebuffer(-1, -1, max, max, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);

    // Using source width/height greater than max 32-bit integer should fail.
    glBlitFramebuffer(max, max, -1, -1, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);

    // Using destination width/height greater than max 32-bit integer should fail.
    glBlitFramebuffer(0, 0, width, height, -1, -1, max, max, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);

    // Using destination width/height greater than max 32-bit integer should fail.
    glBlitFramebuffer(0, 0, width, height, max, max, -1, -1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);

    // Using both source and destination width/height greater than max 32-bit integer should fail.
    glBlitFramebuffer(-1, -1, max, max, -1, -1, max, max, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);

    // Using minimum and maximum integers for all boundaries should fail.
    glBlitFramebuffer(-max - 1, -max - 1, max, max, -max - 1, -max - 1, max, max,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
}

// Test an edge case in D3D11 stencil blitting on the CPU that does not properly clip the
// destination regions
TEST_P(BlitFramebufferTest, BlitFramebufferStencilClipNoIntersection)
{
    GLFramebuffer framebuffers[2];
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffers[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffers[1]);

    GLRenderbuffer renderbuffers[2];
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuffers[0]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 4, 4);
    glFramebufferRenderbuffer(GL_READ_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              renderbuffers[0]);

    glBindRenderbuffer(GL_RENDERBUFFER, renderbuffers[1]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 4, 4);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              renderbuffers[1]);

    glBlitFramebuffer(0, 0, 4, 4, 1 << 24, 1 << 24, 1 << 25, 1 << 25, GL_STENCIL_BUFFER_BIT,
                      GL_NEAREST);
    EXPECT_GL_NO_ERROR();
}

// Test that blit with FBOs with multiple color attachments of different size.
TEST_P(BlitFramebufferTest, BlitWithDifferentSizesColorAttachments)
{
    GLFramebuffer srcFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFramebuffer);
    constexpr GLint kWidth  = 32;
    constexpr GLint kHeight = 48;
    std::array<GLColor, kWidth * kHeight> texture_pattern;

    // Prepare texture pattern
    for (int y = 0; y < kHeight; y++)
    {
        for (int x = 0; x < kWidth; x++)
        {
            switch ((x + 2 * y) % 3)
            {
                case 0:
                    texture_pattern[y * kWidth + x] = GLColor::red;
                    break;
                case 1:
                    texture_pattern[y * kWidth + x] = GLColor::green;
                    break;
                case 2:
                    texture_pattern[y * kWidth + x] = GLColor::blue;
                    break;
                default:
                    break;
            }
        }
    }

    GLTexture largeColorBuffer;
    glBindTexture(GL_TEXTURE_2D, largeColorBuffer);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kWidth, kHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 texture_pattern.data());
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, largeColorBuffer,
                           0);
    EXPECT_GL_NO_ERROR();

    GLTexture smallColorBuffer;
    glBindTexture(GL_TEXTURE_2D, smallColorBuffer);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kWidth / 2, kHeight / 2, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, smallColorBuffer,
                           0);
    EXPECT_GL_NO_ERROR();
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFramebuffer;
    GLRenderbuffer dstRenderbuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, dstRenderbuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kWidth, kHeight);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                              dstRenderbuffer);
    glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFramebuffer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBlitFramebuffer(0, 0, kWidth / 2 + 1, kHeight / 2 + 1, 0, 0, kWidth / 2 + 1, kHeight / 2 + 1,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);

    for (int x = 0; x < kWidth / 2; x++)
    {
        for (int y = 0; y < kHeight / 2; y++)
        {
            switch ((x + 2 * y) % 3)
            {
                case 0:
                    EXPECT_PIXEL_COLOR_EQ(x, y, GLColor::red) << x << " " << y;
                    break;
                case 1:
                    EXPECT_PIXEL_COLOR_EQ(x, y, GLColor::green) << x << " " << y;
                    break;
                case 2:
                    EXPECT_PIXEL_COLOR_EQ(x, y, GLColor::blue) << x << " " << y;
                    break;
                default:
                    break;
            }
        }
    }

    EXPECT_GL_NO_ERROR();
}

// Test that blit with FBOs with large color attachment and small depth attachment.
TEST_P(BlitFramebufferTest, BlitLargeColorSmallDepthAttachments)
{
    constexpr GLint kWidth  = 32;
    constexpr GLint kHeight = 48;
    GLFramebuffer srcFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFramebuffer);

    GLTexture srcLargeColorBuffer;
    glBindTexture(GL_TEXTURE_2D, srcLargeColorBuffer);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kWidth, kHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, srcLargeColorBuffer,
                           0);
    EXPECT_GL_NO_ERROR();

    GLRenderbuffer srcSmallDepthBuffer;
    glBindRenderbuffer(GL_RENDERBUFFER, srcSmallDepthBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, kWidth / 2, kHeight / 2);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                              srcSmallDepthBuffer);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    ANGLE_GL_PROGRAM(drawGreen, essl3_shaders::vs::Simple(), essl3_shaders::fs::Green());
    drawQuad(drawGreen, essl3_shaders::PositionAttrib(), 0.5f);

    GLFramebuffer dstFramebuffer;
    GLRenderbuffer dstColorBuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, dstColorBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kWidth, kHeight);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                              dstColorBuffer);
    GLRenderbuffer dstDepthBuffer;
    glBindRenderbuffer(GL_RENDERBUFFER, dstDepthBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, kWidth, kHeight);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, dstDepthBuffer);
    glClearDepthf(1.0f);
    glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFramebuffer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    // The blit is larger than the size of srcFramebuffer, so the actual blit area is (kWidth / 2) *
    // (kHeight / 2)
    glBlitFramebuffer(0, 0, kWidth / 2 + 1, kHeight / 2 + 1, 0, 0, kWidth / 2 + 1, kHeight / 2 + 1,
                      GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);

    for (int x = 0; x < kWidth / 2; x++)
    {
        for (int y = 0; y < kHeight / 2; y++)
        {
            EXPECT_PIXEL_COLOR_EQ(x, y, GLColor::green) << x << " " << y;
        }
    }

    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    glDepthFunc(GL_LESS);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.7f);

    for (int x = 0; x < kWidth / 2; x++)
    {
        for (int y = 0; y < kHeight / 2; y++)
        {
            EXPECT_PIXEL_COLOR_EQ(x, y, GLColor::green) << x << " " << y;
        }
    }

    EXPECT_GL_NO_ERROR();
}

// Test that blit with FBOs with small color attachment and large depth attachment.
TEST_P(BlitFramebufferTest, BlitSmallColorLargeDepthAttachments)
{
    constexpr GLint kWidth  = 32;
    constexpr GLint kHeight = 48;
    GLFramebuffer srcFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFramebuffer);

    GLTexture srcSmallColorBuffer;
    glBindTexture(GL_TEXTURE_2D, srcSmallColorBuffer);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kWidth / 2, kHeight / 2, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, srcSmallColorBuffer,
                           0);
    EXPECT_GL_NO_ERROR();

    GLRenderbuffer srcLargeDepthBuffer;
    glBindRenderbuffer(GL_RENDERBUFFER, srcLargeDepthBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, kWidth, kHeight);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                              srcLargeDepthBuffer);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    ANGLE_GL_PROGRAM(drawGreen, essl3_shaders::vs::Simple(), essl3_shaders::fs::Green());
    drawQuad(drawGreen, essl3_shaders::PositionAttrib(), 0.5f);

    GLFramebuffer dstFramebuffer;
    GLRenderbuffer dstColorBuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, dstColorBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kWidth, kHeight);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                              dstColorBuffer);
    GLRenderbuffer dstDepthBuffer;
    glBindRenderbuffer(GL_RENDERBUFFER, dstDepthBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, kWidth, kHeight);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, dstDepthBuffer);
    glClearDepthf(1.0f);
    glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFramebuffer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    // The blit is larger than the size of srcFramebuffer, so the actual blit area is (kWidth / 2) *
    // (kHeight / 2)
    glBlitFramebuffer(0, 0, kWidth / 2 + 1, kHeight / 2 + 1, 0, 0, kWidth / 2 + 1, kHeight / 2 + 1,
                      GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
    for (int x = 0; x < kWidth / 2; x++)
    {
        for (int y = 0; y < kHeight / 2; y++)
        {
            EXPECT_PIXEL_COLOR_EQ(x, y, GLColor::green) << x << " " << y;
        }
    }

    ANGLE_GL_PROGRAM(drawRed, essl3_shaders::vs::Simple(), essl3_shaders::fs::Red());
    glDepthFunc(GL_LESS);
    drawQuad(drawRed, essl3_shaders::PositionAttrib(), 0.7f);

    for (int x = 0; x < kWidth / 2; x++)
    {
        for (int y = 0; y < kHeight / 2; y++)
        {
            EXPECT_PIXEL_COLOR_EQ(x, y, GLColor::green) << x << " " << y;
        }
    }

    EXPECT_GL_NO_ERROR();
}

// Covers an edge case with blitting borderline values.
TEST_P(BlitFramebufferTest, OOBWrite)
{
    constexpr size_t length = 0x100000;
    GLFramebuffer rfb;
    GLFramebuffer dfb;
    GLRenderbuffer rb1;
    GLRenderbuffer rb2;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, rfb);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dfb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb1);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 0x1000, 2);
    glBindRenderbuffer(GL_RENDERBUFFER, rb2);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 2, 2);
    glFramebufferRenderbuffer(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              rb1);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              rb2);
    glBlitFramebuffer(1, 0, 0, 1, 1, 0, (2147483648 / 2) - (length / 4) + 1, 1,
                      GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_NEAREST);
    ASSERT_GL_NO_ERROR();
}

// Test that flipped blits don't have off-by-one errors
TEST_P(BlitFramebufferTest, FlippedBlits)
{
    constexpr const GLsizei kWidth  = 11;
    constexpr const GLsizei kHeight = 19;
    glViewport(0, 0, kWidth, kHeight);

    GLRenderbuffer srcColorRB, srcDepthRB, dstColorRB, dstDepthRB;
    GLFramebuffer srcFBO, dstFBO;

    ANGLE_GL_PROGRAM(drawRed, essl1_shaders::vs::Passthrough(), essl1_shaders::fs::Red());
    ANGLE_GL_PROGRAM(drawGreen, essl1_shaders::vs::Passthrough(), essl1_shaders::fs::Green());
    ANGLE_GL_PROGRAM(drawColor, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    glUseProgram(drawColor);
    GLint colorLoc = glGetUniformLocation(drawColor, angle::essl1_shaders::ColorUniform());
    ASSERT_NE(colorLoc, -1);

    // Create source and dest FBOs
    glBindRenderbuffer(GL_RENDERBUFFER, srcColorRB);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kWidth, kHeight);
    glBindRenderbuffer(GL_RENDERBUFFER, srcDepthRB);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8_OES, kWidth, kHeight);

    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, srcColorRB);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              srcDepthRB);

    glBindRenderbuffer(GL_RENDERBUFFER, dstColorRB);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kWidth, kHeight);
    glBindRenderbuffer(GL_RENDERBUFFER, dstDepthRB);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8_OES, kWidth, kHeight);

    glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, dstColorRB);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              dstDepthRB);

    // Fill the source framebuffer with differring values per pixel, so off-by-one errors are more
    // easily found.
    glEnable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glDepthMask(GL_TRUE);
    glEnable(GL_STENCIL_TEST);
    glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    glStencilMask(0xFF);

    auto makeColor = [](GLsizei row, GLsizei col) -> GLColor {
        return GLColor(row * 255 / kHeight, col * 255 / kWidth, (row * 7 + col * 11) % 256, 255);
    };
    auto makeDepth = [](GLsizei row, GLsizei col) -> float {
        return 1.8f * ((row * kWidth + col) % 33 / 32.0f) - 0.9f;
    };
    auto makeStencil = [](GLsizei row, GLsizei col) -> uint8_t {
        return (col * kHeight + row) & 0xFF;
    };

    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    glUseProgram(drawColor);
    for (GLsizei row = 0; row < kHeight; ++row)
    {
        for (GLsizei col = 0; col < kWidth; ++col)
        {
            glScissor(col, row, 1, 1);

            glUniform4fv(colorLoc, 1, makeColor(row, col).toNormalizedVector().data());
            glStencilFunc(GL_ALWAYS, makeStencil(row, col), 0xFF);
            drawQuad(drawColor, essl1_shaders::PositionAttrib(), makeDepth(row, col));
        }
    }

    glDepthFunc(GL_LESS);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);

    auto test = [&](int testIndex, bool flipX, bool flipY, GLint srcOffsetX, GLint srcOffsetY,
                    GLint dstOffsetX, GLint dstOffsetY, GLint width, GLint height) {
        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFBO);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

        glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);

        const GLint srcX0 = srcOffsetX;
        const GLint srcY0 = srcOffsetY;
        const GLint srcX1 = srcOffsetX + width;
        const GLint srcY1 = srcOffsetY + height;

        const GLint dstX0 = flipX ? dstOffsetX + width : dstOffsetX;
        const GLint dstY0 = flipY ? dstOffsetY + height : dstOffsetY;
        const GLint dstX1 = flipX ? dstOffsetX : dstOffsetX + width;
        const GLint dstY1 = flipY ? dstOffsetY : dstOffsetY + height;

        glBlitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1,
                          GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                          GL_NEAREST);

        // Verify results
        glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFBO);

        for (GLsizei row = 0; row < height; ++row)
        {
            for (GLsizei col = 0; col < width; ++col)
            {
                const GLint srcPixelX = col + srcOffsetX;
                const GLint srcPixelY = row + srcOffsetY;
                const GLint dstPixelX = dstOffsetX + (flipX ? width - 1 - col : col);
                const GLint dstPixelY = dstOffsetY + (flipY ? height - 1 - row : row);

                const GLColor expectColor   = makeColor(srcPixelY, srcPixelX);
                const float expectDepth     = makeDepth(srcPixelY, srcPixelX);
                const uint8_t expectStencil = makeStencil(srcPixelY, srcPixelX);

                // Verify color
                EXPECT_PIXEL_COLOR_EQ(dstPixelX, dstPixelY, expectColor)
                    << testIndex << " " << flipX << " " << flipY << " " << row << " " << col;

                glEnable(GL_SCISSOR_TEST);
                glScissor(dstPixelX, dstPixelY, 1, 1);

                // Verify depth and stencil
                glStencilFunc(GL_EQUAL, expectStencil, 0xFF);
                drawQuad(drawRed, essl1_shaders::PositionAttrib(), expectDepth - 0.05);
                drawQuad(drawGreen, essl1_shaders::PositionAttrib(), expectDepth + 0.05);

                EXPECT_PIXEL_COLOR_EQ(dstPixelX, dstPixelY, GLColor::red)
                    << testIndex << " " << flipX << " " << flipY << " " << row << " " << col;
            }
        }
    };

    for (int flipX = 0; flipX < 2; ++flipX)
    {
        for (int flipY = 0; flipY < 2; ++flipY)
        {
            // Test 0, full sized blit
            test(0, flipX != 0, flipY != 0, 0, 0, 0, 0, kWidth, kHeight);
            // Test 1, blit only one pixel
            test(1, flipX != 0, flipY != 0, kWidth / 3, kHeight / 7, 2 * kWidth / 5,
                 3 * kHeight / 4, 1, 1);
            // Test 2, random region
            test(2, flipX != 0, flipY != 0, kWidth / 5, 2 * kHeight / 7, kWidth / 6, kHeight / 4,
                 kWidth / 2, kHeight / 2);
        }
    }
}

// Test blitting a depthStencil buffer with multiple depth values to a larger size.
TEST_P(BlitFramebufferTest, BlitDepthStencilPixelByPixel)
{
    BlitDepthStencilPixelByPixelTestHelper(false /* mesaYFlip */);
}

// Same as BlitDepthStencilPixelByPixel, but with y-flip flag set.
TEST_P(BlitFramebufferTest, BlitDepthStencilPixelByPixelMesaYFlip)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    BlitDepthStencilPixelByPixelTestHelper(true /* mesaYFlip */);
}

// Regression test for a bug in the Vulkan backend where vkCmdResolveImage was used with
// out-of-bounds regions.
TEST_P(BlitFramebufferTestES31, OOBResolve)
{
    constexpr GLint kWidth  = 16;
    constexpr GLint kHeight = 32;

    // Read framebuffer is multisampled.
    GLTexture readTexture;
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, readTexture);
    glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, kWidth, kHeight, GL_TRUE);

    GLFramebuffer readFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE,
                           readTexture, 0);
    ASSERT_GL_NO_ERROR();
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    // Draw framebuffer is single sampled.
    GLTexture drawTexture;
    glBindTexture(GL_TEXTURE_2D, drawTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kWidth, kHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 nullptr);
    glGenerateMipmap(GL_TEXTURE_2D);

    GLFramebuffer drawFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, drawFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, drawTexture, 0);
    ASSERT_GL_NO_ERROR();
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_RECT_EQ(0, 0, kWidth, kHeight, GLColor::green);

    // Resolve the read framebuffer, using bounds that are outside the size of the image.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, readFbo);
    glBlitFramebuffer(-kWidth * 2, -kHeight * 3, kWidth * 11, kHeight * 8, -kWidth * 2,
                      -kHeight * 3, kWidth * 11, kHeight * 8, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, drawFbo);
    EXPECT_PIXEL_RECT_EQ(0, 0, kWidth, kHeight, GLColor::red);
}

// Regression test for a bug in the Vulkan backend where vkCmdResolveImage was using the src extents
// as the resolve area instead of the area passed to glBlitFramebuffer.
TEST_P(BlitFramebufferTestES31, PartialResolve)
{
    constexpr GLint kWidth  = 16;
    constexpr GLint kHeight = 32;

    // Read framebuffer is multisampled.
    GLTexture readTexture;
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, readTexture);
    glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, kWidth, kHeight, GL_TRUE);

    GLFramebuffer readFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE,
                           readTexture, 0);
    ASSERT_GL_NO_ERROR();
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    // Draw framebuffer is single sampled.  It's bound to a texture with base level the same size as
    // the read framebuffer, but it's bound to mip 1.
    GLTexture drawTexture;
    glBindTexture(GL_TEXTURE_2D, drawTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kWidth, kHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 nullptr);
    glGenerateMipmap(GL_TEXTURE_2D);

    GLFramebuffer drawFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, drawFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, drawTexture, 1);
    ASSERT_GL_NO_ERROR();
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    EXPECT_PIXEL_RECT_EQ(0, 0, kWidth / 2, kHeight / 2, GLColor::green);

    constexpr GLint kResolveX0 = 1;
    constexpr GLint kResolveY0 = 2;
    constexpr GLint kResolveX1 = 4;
    constexpr GLint kResolveY1 = 6;

    // Resolve only a portion of the read framebuffer.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, readFbo);
    glBlitFramebuffer(kResolveX0, kResolveY0, kResolveX1, kResolveY1, kResolveX0, kResolveY0,
                      kResolveX1, kResolveY1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, drawFbo);
    EXPECT_PIXEL_RECT_EQ(0, 0, kWidth / 2, kResolveY0, GLColor::green);
    EXPECT_PIXEL_RECT_EQ(0, 0, kResolveX0, kHeight / 2, GLColor::green);
    EXPECT_PIXEL_RECT_EQ(kResolveX1, 0, kWidth / 2 - kResolveX1, kHeight / 2, GLColor::green);
    EXPECT_PIXEL_RECT_EQ(0, kResolveY1, kWidth / 2, kHeight / 2 - kResolveY1, GLColor::green);

    EXPECT_PIXEL_RECT_EQ(kResolveX0, kResolveY0, kResolveX1 - kResolveX0, kResolveY1 - kResolveY0,
                         GLColor::red);
}

// Test that a draw call to a small FBO followed by a resolve of a large FBO works.
TEST_P(BlitFramebufferTestES31, DrawToSmallFBOThenResolveLargeFBO)
{
    std::array<GLFramebuffer, 2> fboMS;
    std::array<GLTexture, 2> textureMS;
    GLFramebuffer fboSS;
    GLTexture textureSS;

    // A bug in the Vulkan backend grew the render area of the previous render pass on blit, even
    // though the previous render pass belonged to an unrelated framebuffer.  This test only needs
    // to make sure that the FBO being resolved is not strictly smaller than the previous FBO which
    // was drawn to.
    constexpr GLsizei kLargeWidth  = 127;
    constexpr GLsizei kLargeHeight = 54;
    constexpr GLsizei kSmallWidth  = 37;
    constexpr GLsizei kSmallHeight = 79;

    ANGLE_GL_PROGRAM(drawRed, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());

    // Create resolve target.
    glBindTexture(GL_TEXTURE_2D, textureSS);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kLargeWidth, kLargeHeight);

    glBindFramebuffer(GL_FRAMEBUFFER, fboSS);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textureSS, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // Create multisampled framebuffers and draw into them one by one.
    for (size_t fboIndex = 0; fboIndex < 2; ++fboIndex)
    {
        const GLsizei width  = fboIndex == 0 ? kLargeWidth : kSmallWidth;
        const GLsizei height = fboIndex == 0 ? kLargeHeight : kSmallHeight;

        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, textureMS[fboIndex]);
        glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, width, height, GL_TRUE);

        glBindFramebuffer(GL_FRAMEBUFFER, fboMS[fboIndex]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE,
                               textureMS[fboIndex], 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        glViewport(0, 0, width, height);
        drawQuad(drawRed, essl1_shaders::PositionAttrib(), 0.8f);
        EXPECT_GL_NO_ERROR();
    }

    // Resolve the first FBO
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fboSS);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fboMS[0]);

    glViewport(0, 0, kLargeWidth, kLargeHeight);
    glBlitFramebuffer(0, 0, kLargeWidth, kLargeHeight, 0, 0, kLargeWidth, kLargeHeight,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    // Verify the resolve
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fboSS);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(kLargeWidth - 1, kLargeHeight - 1, GLColor::red);
}

// Blit a multisampled RGBX8 framebuffer to an RGB8 framebuffer.
TEST_P(BlitFramebufferTestES31, BlitMultisampledRGBX8ToRGB8)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_rgbx_internal_format"));

    constexpr const GLsizei kWidth  = 256;
    constexpr const GLsizei kHeight = 256;

    GLTexture textureMS;
    GLRenderbuffer targetRBO;
    GLFramebuffer sourceFBO, targetFBO;

    // Initialize a source multisampled FBO with checker pattern
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, textureMS);
    glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBX8_ANGLE, kWidth, kHeight,
                              GL_TRUE);
    EXPECT_GL_NO_ERROR();
    glBindFramebuffer(GL_FRAMEBUFFER, sourceFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE,
                           textureMS, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    ANGLE_GL_PROGRAM(checkerProgram, essl1_shaders::vs::Passthrough(),
                     essl1_shaders::fs::Checkered());
    glViewport(0, 0, kWidth, kHeight);
    glBindFramebuffer(GL_FRAMEBUFFER, sourceFBO);
    drawQuad(checkerProgram, essl1_shaders::PositionAttrib(), 0.5f);
    EXPECT_GL_NO_ERROR();

    // Initialize the destination FBO
    initColorFBO(&targetFBO, &targetRBO, GL_RGB8, kWidth, kHeight);
    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, targetFBO);
    EXPECT_GL_NO_ERROR();

    glViewport(0, 0, kWidth, kHeight);

    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Scale down without flipping.
    glBlitFramebuffer(0, 0, kWidth, kHeight, 0, 0, kWidth, kHeight, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    EXPECT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);

    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, kHeight / 4, GLColor::red);
    EXPECT_PIXEL_COLOR_EQ(kWidth / 4, 3 * kHeight / 4, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, kHeight / 4, GLColor::blue);
    EXPECT_PIXEL_COLOR_EQ(3 * kWidth / 4, 3 * kHeight / 4, GLColor::yellow);
}

// Test resolving a multisampled texture with blit. Draw flipped, resolve with read fbo flipped.
TEST_P(BlitFramebufferTestES31, MultisampleFlippedResolveReadWithBlitAndFlippedDraw)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    constexpr int kSize = 16;
    glViewport(0, 0, kSize, kSize);

    GLFramebuffer msaaFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, msaaFBO);

    glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, texture);
    glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, kSize, kSize, false);
    ASSERT_GL_NO_ERROR();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, texture,
                           0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    ANGLE_GL_PROGRAM(gradientProgram, essl1_shaders::vs::Passthrough(),
                     essl1_shaders::fs::RedGreenGradient());
    drawQuad(gradientProgram, essl1_shaders::PositionAttrib(), 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    // Create another FBO to resolve the multisample buffer into.
    GLTexture resolveTexture;
    GLFramebuffer resolveFBO;
    glBindTexture(GL_TEXTURE_2D, resolveTexture);
    constexpr int kResolveFBOWidth  = kSize - 3;
    constexpr int kResolveFBOHeight = kSize - 2;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kResolveFBOWidth, kResolveFBOHeight, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, resolveFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolveTexture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, msaaFBO);
    glFramebufferParameteriMESA(GL_READ_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFBO);
    glBlitFramebuffer(0, 0, kResolveFBOWidth, kResolveFBOHeight, 0, 0, kResolveFBOWidth,
                      kResolveFBOHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, resolveFBO);
    constexpr uint8_t kHalfPixelGradient = 256 / kSize / 2;
    EXPECT_PIXEL_NEAR(0, 0, kHalfPixelGradient, kHalfPixelGradient, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(kResolveFBOWidth - 1, 0, 199, kHalfPixelGradient, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(0, kResolveFBOHeight - 1, kHalfPixelGradient, 215, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(kResolveFBOWidth - 1, kResolveFBOHeight - 1, 199, 215, 0, 255, 1.0);
}

// Test resolving a multisampled texture with blit. Draw non-flipped, resolve with read fbo flipped.
TEST_P(BlitFramebufferTestES31, MultisampleFlippedResolveReadWithBlitAndNonFlippedDraw)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    constexpr int kSize = 16;
    glViewport(0, 0, kSize, kSize);

    GLFramebuffer msaaFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, msaaFBO);

    // Draw non-flipped - explicitly set y-flip to 0.
    glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 0);

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, texture);
    glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, kSize, kSize, false);
    ASSERT_GL_NO_ERROR();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, texture,
                           0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    ANGLE_GL_PROGRAM(gradientProgram, essl1_shaders::vs::Passthrough(),
                     essl1_shaders::fs::RedGreenGradient());
    drawQuad(gradientProgram, essl1_shaders::PositionAttrib(), 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    // Create another FBO to resolve the multisample buffer into.
    GLTexture resolveTexture;
    GLFramebuffer resolveFBO;
    glBindTexture(GL_TEXTURE_2D, resolveTexture);
    constexpr int kResolveFBOWidth  = kSize - 3;
    constexpr int kResolveFBOHeight = kSize - 2;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kResolveFBOWidth, kResolveFBOHeight, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, resolveFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolveTexture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, msaaFBO);
    // Resolve with read fbo flipped and draw fbo non-flipped
    glFramebufferParameteriMESA(GL_READ_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFBO);
    glBlitFramebuffer(0, 0, kResolveFBOWidth, kResolveFBOHeight, 0, 0, kResolveFBOWidth,
                      kResolveFBOHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, resolveFBO);
    constexpr uint8_t kHalfPixelGradient = 256 / kSize / 2;
    EXPECT_PIXEL_NEAR(0, 0, kHalfPixelGradient, 255 - kHalfPixelGradient, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(kResolveFBOWidth - 1, 0, 199, 255 - kHalfPixelGradient, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(0, kResolveFBOHeight - 1, kHalfPixelGradient, 40, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(kResolveFBOWidth - 1, kResolveFBOHeight - 1, 199, 40, 0, 255, 1.0);
}

// Test resolving a multisampled texture with blit. Draw non-flipped, resolve with draw fbo flipped
TEST_P(BlitFramebufferTestES31, MultisampleFlippedResolveDrawWithBlitAndNonFlippedDraw)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    constexpr int kSize = 16;
    glViewport(0, 0, kSize, kSize);

    GLFramebuffer msaaFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, msaaFBO);

    // Draw non-flipped - explicitly set y-flip to 0.
    glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 0);

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, texture);
    glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, kSize, kSize, false);
    ASSERT_GL_NO_ERROR();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, texture,
                           0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    ANGLE_GL_PROGRAM(gradientProgram, essl1_shaders::vs::Passthrough(),
                     essl1_shaders::fs::RedGreenGradient());
    drawQuad(gradientProgram, essl1_shaders::PositionAttrib(), 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    // Create another FBO to resolve the multisample buffer into.
    GLTexture resolveTexture;
    GLFramebuffer resolveFBO;
    glBindTexture(GL_TEXTURE_2D, resolveTexture);
    constexpr int kResolveFBOWidth  = kSize - 3;
    constexpr int kResolveFBOHeight = kSize - 2;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kResolveFBOWidth, kResolveFBOHeight, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, resolveFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolveTexture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, msaaFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFBO);
    // Resolve with draw fbo flipped and read fbo non-flipped.
    glFramebufferParameteriMESA(GL_READ_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 0);
    glFramebufferParameteriMESA(GL_DRAW_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);
    glBlitFramebuffer(0, 0, kResolveFBOWidth, kResolveFBOHeight, 0, 0, kResolveFBOWidth,
                      kResolveFBOHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, resolveFBO);
    constexpr uint8_t kHalfPixelGradient = 256 / kSize / 2;
    EXPECT_PIXEL_NEAR(0, 0, kHalfPixelGradient, kHalfPixelGradient, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(kResolveFBOWidth - 1, 0, 199, kHalfPixelGradient, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(0, kResolveFBOHeight - 1, kHalfPixelGradient, 215, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(kResolveFBOWidth - 1, kResolveFBOHeight - 1, 199, 215, 0, 255, 1.0);
}

// Test resolving a multisampled texture with blit. Draw non-flipped, resolve with both read and
// draw fbos flipped
TEST_P(BlitFramebufferTestES31, MultisampleFlippedResolveWithBlitAndNonFlippedDraw)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    constexpr int kSize = 16;
    glViewport(0, 0, kSize, kSize);

    GLFramebuffer msaaFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, msaaFBO);

    // Draw non-flipped - explicitly set y-flip to 0.
    glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 0);

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, texture);
    glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, kSize, kSize, false);
    ASSERT_GL_NO_ERROR();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, texture,
                           0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    ANGLE_GL_PROGRAM(gradientProgram, essl1_shaders::vs::Passthrough(),
                     essl1_shaders::fs::RedGreenGradient());
    drawQuad(gradientProgram, essl1_shaders::PositionAttrib(), 0.5f, 1.0f, true);
    ASSERT_GL_NO_ERROR();

    // Create another FBO to resolve the multisample buffer into.
    GLTexture resolveTexture;
    GLFramebuffer resolveFBO;
    constexpr int kResolveFBOWidth  = kSize - 3;
    constexpr int kResolveFBOHeight = kSize - 2;
    glBindTexture(GL_TEXTURE_2D, resolveTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kResolveFBOWidth, kResolveFBOHeight, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, resolveFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolveTexture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, msaaFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFBO);
    // Resolve with draw and read fbo flipped.
    glFramebufferParameteriMESA(GL_READ_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);
    glFramebufferParameteriMESA(GL_DRAW_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);
    glBlitFramebuffer(0, 0, kResolveFBOWidth, kResolveFBOHeight, 0, 0, kResolveFBOWidth,
                      kResolveFBOHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, resolveFBO);
    constexpr uint8_t kHalfPixelGradient = 256 / kSize / 2;
    EXPECT_PIXEL_NEAR(0, 0, kHalfPixelGradient, 255 - kHalfPixelGradient, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(kResolveFBOWidth - 1, 0, 199, 255 - kHalfPixelGradient, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(0, kResolveFBOHeight - 1, kHalfPixelGradient, 40, 0, 255, 1.0);
    EXPECT_PIXEL_NEAR(kResolveFBOWidth - 1, kResolveFBOHeight - 1, 199, 40, 0, 255, 1.0);
}

// Test resolving cleared 4x renderbuffers with blits: color into a texture, as WebGL resolves its
// antialiased drawing buffer, for the whole renderbuffer and for part of it, and depth and stencil
// into renderbuffers, whose values the depth and stencil tests then check.
TEST_P(BlitFramebufferTest, ResolveClearedRenderbuffers)
{
    constexpr GLsizei kSize = 16;

    for (GLenum colorFormat : {GL_RGBA8, GL_RGB8})
    {
        for (bool partialResolve : {false, true})
        {
            SCOPED_TRACE(::testing::Message()
                         << "color format 0x" << std::hex << colorFormat << std::dec
                         << (partialResolve ? ", partial resolve" : ", whole resolve"));
            // x0, y0, x1, y1.
            const std::array<GLint, 4> area = partialResolve
                                                  ? std::array<GLint, 4>{3, 2, 11, 13}
                                                  : std::array<GLint, 4>{0, 0, kSize, kSize};

            GLRenderbuffer color;
            glBindRenderbuffer(GL_RENDERBUFFER, color);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, colorFormat, kSize, kSize);
            GLFramebuffer multisampledFramebuffer;
            glBindFramebuffer(GL_FRAMEBUFFER, multisampledFramebuffer);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
            ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE, glCheckFramebufferStatus(GL_FRAMEBUFFER));
            glClearColor(1, 0, 1, 0.5f);
            glClear(GL_COLOR_BUFFER_BIT);

            const bool hasAlpha = colorFormat == GL_RGBA8;
            GLTexture texture;
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexImage2D(GL_TEXTURE_2D, 0, hasAlpha ? GL_RGBA : GL_RGB, kSize, kSize, 0,
                         hasAlpha ? GL_RGBA : GL_RGB, GL_UNSIGNED_BYTE, nullptr);
            GLFramebuffer resolvedFramebuffer;
            glBindFramebuffer(GL_FRAMEBUFFER, resolvedFramebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
            glClearColor(1, 1, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);

            glBindFramebuffer(GL_READ_FRAMEBUFFER, multisampledFramebuffer);
            glBlitFramebuffer(area[0], area[1], area[2], area[3], area[0], area[1], area[2],
                              area[3], GL_COLOR_BUFFER_BIT, GL_NEAREST);
            ASSERT_GL_NO_ERROR();

            glBindFramebuffer(GL_READ_FRAMEBUFFER, resolvedFramebuffer);
            const GLColor resolved(255, 0, 255, hasAlpha ? 128 : 255);
            for (GLint y = 0; y < kSize; ++y)
            {
                for (GLint x = 0; x < kSize; ++x)
                {
                    const bool inside = x >= area[0] && x < area[2] && y >= area[1] && y < area[3];
                    const GLColor expected = inside ? resolved : GLColor::yellow;
                    EXPECT_PIXEL_COLOR_NEAR(x, y, expected, 1);
                }
            }
        }
    }

    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    glUseProgram(program);
    const GLint colorLocation = glGetUniformLocation(program, essl1_shaders::ColorUniform());
    ASSERT_NE(-1, colorLocation);

    for (GLenum depthStencilFormat :
         {GL_DEPTH24_STENCIL8, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT32F,
          GL_STENCIL_INDEX8})
    {
        SCOPED_TRACE(::testing::Message()
                     << "depth/stencil format 0x" << std::hex << depthStencilFormat);
        const bool hasDepth = depthStencilFormat != GL_STENCIL_INDEX8;
        const bool hasStencil =
            depthStencilFormat == GL_DEPTH24_STENCIL8 || depthStencilFormat == GL_STENCIL_INDEX8;
        const GLbitfield mask =
            (hasDepth ? GL_DEPTH_BUFFER_BIT : 0) | (hasStencil ? GL_STENCIL_BUFFER_BIT : 0);
        const GLenum attachment = hasDepth && hasStencil ? GL_DEPTH_STENCIL_ATTACHMENT
                                  : hasDepth             ? GL_DEPTH_ATTACHMENT
                                                         : GL_STENCIL_ATTACHMENT;

        std::array<GLRenderbuffer, 2> color;
        std::array<GLRenderbuffer, 2> depthStencil;
        std::array<GLFramebuffer, 2> framebuffers;
        for (int i = 0; i < 2; ++i)
        {
            const GLsizei samples = i == 0 ? 4 : 0;
            glBindRenderbuffer(GL_RENDERBUFFER, color[i]);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, kSize, kSize);
            glBindRenderbuffer(GL_RENDERBUFFER, depthStencil[i]);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, depthStencilFormat, kSize,
                                             kSize);
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffers[i]);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                      color[i]);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, attachment, GL_RENDERBUFFER, depthStencil[i]);
            ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE, glCheckFramebufferStatus(GL_FRAMEBUFFER));
            glClearColor(0, 0, 1, 1);
            glClearDepthf(i == 0 ? 0.25f : 1.0f);
            glClearStencil(i == 0 ? 3 : 0);
            glClear(GL_COLOR_BUFFER_BIT | mask);
        }

        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffers[0]);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffers[1]);
        glBlitFramebuffer(0, 0, kSize, kSize, 0, 0, kSize, kSize, mask, GL_NEAREST);
        ASSERT_GL_NO_ERROR();

        // Green passes the tests against depth 0.25 and stencil 3, and doesn't write depth. Red
        // fails the depth test against depth 0.25, which it would pass against the cleared depth
        // 1.0, then the stencil test.
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffers[1]);
        glViewport(0, 0, kSize, kSize);
        if (hasDepth)
        {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
        }
        if (hasStencil)
        {
            glEnable(GL_STENCIL_TEST);
            glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        }
        glStencilFunc(GL_EQUAL, 3, 0xFF);
        glUniform4f(colorLocation, 0, 1, 0, 1);
        glDepthMask(GL_FALSE);
        drawQuad(program, essl1_shaders::PositionAttrib(), hasDepth ? -0.6f : 0.0f);
        glDepthMask(GL_TRUE);
        glUniform4f(colorLocation, 1, 0, 0, 1);
        if (hasDepth)
        {
            drawQuad(program, essl1_shaders::PositionAttrib(), -0.4f);
        }
        if (hasStencil)
        {
            glStencilFunc(GL_EQUAL, 2, 0xFF);
            drawQuad(program, essl1_shaders::PositionAttrib(), -0.9f);
        }
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_STENCIL_TEST);
        ASSERT_GL_NO_ERROR();

        EXPECT_PIXEL_RECT_EQ(0, 0, kSize, kSize, GLColor::green);
    }
}

// The antialiased drawing buffer of WebGL: draws into a framebuffer of 4x renderbuffers, with the
// depth or stencil test, then resolves it into a single-sampled texture with a blit. The drawing is
// a red triangle on blue, with edges that aren't horizontal, vertical or diagonal. Draws with the
// ANGLE extension entry points if useANGLEEntryPoints is true.
void DrawAntialiasedTriangleAndResolve(GLenum colorFormat,
                                       GLenum depthStencilFormat,
                                       bool partialResolve,
                                       bool useANGLEEntryPoints)
{
    constexpr GLsizei kSize = 64;
    // The triangle, in normalized device coordinates.
    constexpr std::array<std::array<float, 2>, 3> kTriangle = {
        {{-1.0f, -1.0f}, {1.0f, -0.3f}, {-0.2f, 1.0f}}};
    // The resolved rectangle, x0, y0, x1, y1.
    const std::array<GLint, 4> resolveArea = partialResolve
                                                 ? std::array<GLint, 4>{8, 4, 48, 54}
                                                 : std::array<GLint, 4>{0, 0, kSize, kSize};

    const bool hasDepth = depthStencilFormat == GL_DEPTH24_STENCIL8 ||
                          depthStencilFormat == GL_DEPTH_COMPONENT24 ||
                          depthStencilFormat == GL_DEPTH_COMPONENT16;
    const bool hasStencil =
        depthStencilFormat == GL_DEPTH24_STENCIL8 || depthStencilFormat == GL_STENCIL_INDEX8;

    auto renderbufferStorageMultisample = [&](GLenum internalFormat) {
        if (useANGLEEntryPoints)
        {
            glRenderbufferStorageMultisampleANGLE(GL_RENDERBUFFER, 4, internalFormat, kSize, kSize);
        }
        else
        {
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, internalFormat, kSize, kSize);
        }
    };

    GLFramebuffer multisampledFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, multisampledFramebuffer);
    GLRenderbuffer color;
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    renderbufferStorageMultisample(colorFormat);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    GLRenderbuffer depthStencil;
    if (depthStencilFormat != GL_NONE)
    {
        glBindRenderbuffer(GL_RENDERBUFFER, depthStencil);
        renderbufferStorageMultisample(depthStencilFormat);
        if (hasDepth)
        {
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                                      depthStencil);
        }
        if (hasStencil)
        {
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                                      depthStencil);
        }
    }
    ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE, glCheckFramebufferStatus(GL_FRAMEBUFFER));
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    ASSERT_EQ(4, samples);
    ASSERT_GL_NO_ERROR();

    // Clear as WebGL clears the drawing buffer.
    glViewport(0, 0, kSize, kSize);
    glClearColor(0, 0, 0, 0);
    glClearDepthf(1);
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    glUseProgram(program);
    const GLint colorLocation    = glGetUniformLocation(program, essl1_shaders::ColorUniform());
    const GLint positionLocation = glGetAttribLocation(program, essl1_shaders::PositionAttrib());
    ASSERT_NE(-1, colorLocation);
    ASSERT_NE(-1, positionLocation);

    GLBuffer vertexBuffer;
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glEnableVertexAttribArray(positionLocation);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    auto drawTriangles = [&](const std::vector<float> &vertices, const GLColor &drawColor) {
        glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(),
                     GL_STATIC_DRAW);
        const angle::Vector4 colorValue = drawColor.toNormalizedVector();
        glUniform4f(colorLocation, colorValue[0], colorValue[1], colorValue[2], colorValue[3]);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices.size() / 3));
    };
    auto quad = [](float z) {
        return std::vector<float>{-1, -1, z, 1, -1, z, -1, 1, z, -1, 1, z, 1, -1, z, 1, 1, z};
    };
    const std::vector<float> triangle = {kTriangle[0][0], kTriangle[0][1], -0.5f,
                                         kTriangle[1][0], kTriangle[1][1], -0.5f,
                                         kTriangle[2][0], kTriangle[2][1], -0.5f};

    if (!hasDepth && !hasStencil)
    {
        drawTriangles(quad(0.5f), GLColor::blue);
        drawTriangles(triangle, GLColor::red);
    }
    else
    {
        // The triangle is drawn first. The depth or stencil test keeps it, sample by sample, when
        // blue is drawn over everything. Then green fails the tests everywhere.
        if (hasDepth)
        {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
        }
        if (hasStencil)
        {
            glEnable(GL_STENCIL_TEST);
            glStencilFunc(GL_ALWAYS, 1, 0xFF);
            glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        }
        drawTriangles(triangle, GLColor::red);
        if (hasStencil)
        {
            glStencilFunc(GL_EQUAL, 0, 0xFF);
            glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        }
        drawTriangles(quad(0.5f), GLColor::blue);
        if (hasDepth)
        {
            drawTriangles(quad(0.9f), GLColor::green);
        }
        if (hasStencil)
        {
            glStencilFunc(GL_EQUAL, 2, 0xFF);
            drawTriangles(quad(-0.9f), GLColor::green);
        }
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_STENCIL_TEST);
    }
    ASSERT_GL_NO_ERROR();

    // The single-sampled texture, cleared to yellow, which the parts that aren't resolved keep.
    const bool hasAlpha = colorFormat == GL_RGBA8;
    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, hasAlpha ? GL_RGBA : GL_RGB, kSize, kSize, 0,
                 hasAlpha ? GL_RGBA : GL_RGB, GL_UNSIGNED_BYTE, nullptr);
    GLFramebuffer resolvedFramebuffer;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolvedFramebuffer);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    ASSERT_GLENUM_EQ(GL_FRAMEBUFFER_COMPLETE, glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER));
    glClearColor(1, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, multisampledFramebuffer);
    if (useANGLEEntryPoints)
    {
        glBlitFramebufferANGLE(resolveArea[0], resolveArea[1], resolveArea[2], resolveArea[3],
                               resolveArea[0], resolveArea[1], resolveArea[2], resolveArea[3],
                               GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    else
    {
        glBlitFramebuffer(resolveArea[0], resolveArea[1], resolveArea[2], resolveArea[3],
                          resolveArea[0], resolveArea[1], resolveArea[2], resolveArea[3],
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, resolvedFramebuffer);
    std::vector<GLColor> pixels(kSize * kSize);
    glReadPixels(0, 0, kSize, kSize, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    ASSERT_GL_NO_ERROR();

    // The signed distance of a pixel center from each edge of the triangle, in pixels, is positive
    // inside the triangle.
    std::array<std::array<float, 2>, 3> windowVertices;
    for (size_t i = 0; i < kTriangle.size(); ++i)
    {
        windowVertices[i] = {(kTriangle[i][0] + 1) * kSize / 2, (kTriangle[i][1] + 1) * kSize / 2};
    }
    auto edgeDistance = [&](size_t edge, float x, float y) {
        const std::array<float, 2> &a = windowVertices[edge];
        const std::array<float, 2> &b = windowVertices[(edge + 1) % 3];
        const float dx                = b[0] - a[0];
        const float dy                = b[1] - a[1];
        return (dx * (y - a[1]) - dy * (x - a[0])) / std::sqrt(dx * dx + dy * dy);
    };

    int edgePixels                        = 0;
    int wrongPixels                       = 0;
    constexpr int kMaxReportedWrongPixels = 10;
    for (int y = 0; y < kSize; ++y)
    {
        for (int x = 0; x < kSize; ++x)
        {
            const GLColor &actual = pixels[y * kSize + x];
            bool correct          = true;
            if (x < resolveArea[0] || x >= resolveArea[2] || y < resolveArea[1] ||
                y >= resolveArea[3])
            {
                correct = actual == GLColor::yellow;
            }
            else
            {
                float minDistance = std::numeric_limits<float>::max();
                bool inside       = true;
                for (size_t edge = 0; edge < 3; ++edge)
                {
                    const float distance = edgeDistance(edge, x + 0.5f, y + 0.5f);
                    minDistance          = std::min(minDistance, std::abs(distance));
                    inside               = inside && distance > 0;
                }
                if (minDistance > 1.0f)
                {
                    // Pixels away from the edges are exact.
                    correct = actual == (inside ? GLColor::red : GLColor::blue);
                }
                else
                {
                    // Pixels on the edges are the average of their red and blue samples.
                    correct = actual.G == 0 && actual.A == 255 &&
                              std::abs(int(actual.R) + int(actual.B) - 255) <= 2;
                    if (actual.R != 0 && actual.R != 255)
                    {
                        ++edgePixels;
                    }
                }
            }
            if (!correct && wrongPixels++ < kMaxReportedWrongPixels)
            {
                ADD_FAILURE() << "pixel (" << x << ", " << y << ") is " << actual;
            }
        }
    }
    EXPECT_EQ(0, wrongPixels);
    // The triangle edges cross about 190 pixels, or about 90 for the partial resolve, most of which
    // have some of their samples inside.
    EXPECT_GE(edgePixels, partialResolve ? 30 : 80);
}

// Test the antialiased drawing buffer of WebGL 2.0: drawing into 4x renderbuffers, with the depth
// or stencil test, and resolving them into a texture. For each color and depth/stencil format of
// the WebGL drawing buffer, and for the whole drawing buffer and part of it.
TEST_P(BlitFramebufferTest, AntialiasedDrawingBuffer)
{
    for (GLenum colorFormat : {GL_RGBA8, GL_RGB8})
    {
        for (GLenum depthStencilFormat : {GL_NONE, GL_DEPTH24_STENCIL8, GL_DEPTH_COMPONENT24,
                                          GL_DEPTH_COMPONENT16, GL_STENCIL_INDEX8})
        {
            for (bool partialResolve : {false, true})
            {
                SCOPED_TRACE(::testing::Message()
                             << "color format 0x" << std::hex << colorFormat
                             << ", depth/stencil format 0x" << depthStencilFormat << std::dec
                             << (partialResolve ? ", partial resolve" : ", whole resolve"));
                DrawAntialiasedTriangleAndResolve(colorFormat, depthStencilFormat, partialResolve,
                                                  /*useANGLEEntryPoints=*/false);
            }
        }
    }
}

// Test the antialiased drawing buffer of WebGL 1.0, with the extension entry points: drawing into
// 4x renderbuffers, with the depth or stencil test, and resolving them into a texture. For each
// color and depth/stencil format of the WebGL drawing buffer. GL_ANGLE_framebuffer_blit resolves
// only whole framebuffers.
TEST_P(BlitFramebufferANGLETest, AntialiasedDrawingBuffer)
{
    // The WebGPU backend exposes the extensions of the drawing buffer.
    if (IsWebGPU())
    {
        ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_framebuffer_multisample"));
        ASSERT_TRUE(IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit"));
        ASSERT_TRUE(IsGLExtensionEnabled("GL_OES_rgb8_rgba8"));
    }
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_ANGLE_framebuffer_multisample") ||
                       !IsGLExtensionEnabled("GL_ANGLE_framebuffer_blit") ||
                       !IsGLExtensionEnabled("GL_OES_rgb8_rgba8"));

    for (GLenum colorFormat : {GL_RGBA8_OES, GL_RGB8_OES})
    {
        for (GLenum depthStencilFormat :
             {GL_NONE, GL_DEPTH24_STENCIL8_OES, GL_DEPTH_COMPONENT24_OES, GL_DEPTH_COMPONENT16,
              GL_STENCIL_INDEX8})
        {
            if ((depthStencilFormat == GL_DEPTH24_STENCIL8_OES &&
                 !IsGLExtensionEnabled("GL_OES_packed_depth_stencil")) ||
                (depthStencilFormat == GL_DEPTH_COMPONENT24_OES &&
                 !IsGLExtensionEnabled("GL_OES_depth24")))
            {
                continue;
            }
            SCOPED_TRACE(::testing::Message() << "color format 0x" << std::hex << colorFormat
                                              << ", depth/stencil format 0x" << depthStencilFormat);
            DrawAntialiasedTriangleAndResolve(colorFormat, depthStencilFormat,
                                              /*partialResolve=*/false,
                                              /*useANGLEEntryPoints=*/true);
        }
    }
}

// Test resolving into smaller framebuffer.
TEST_P(BlitFramebufferTest, ResolveIntoSmallerFramebuffer)
{
    constexpr std::array<GLuint, 2> kSize = {40, 32};
    glViewport(0, 0, kSize[0], kSize[0]);

    std::array<GLRenderbuffer, 2> rbo;
    std::array<GLFramebuffer, 2> fbo;

    for (int i = 0; i < 2; ++i)
    {
        glBindRenderbuffer(GL_RENDERBUFFER, rbo[i]);
        if (i == 0)
        {
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, kSize[i], kSize[i]);
        }
        else
        {
            glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kSize[i], kSize[i]);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[i]);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo[i]);
    }

    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());
    glUseProgram(program);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo[0]);
    drawQuad(program, essl1_shaders::PositionAttrib(), 0.3f);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo[1]);
    glBlitFramebuffer(0, 0, kSize[1], kSize[1], 0, 0, kSize[1], kSize[1], GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[1]);
    EXPECT_PIXEL_RECT_EQ(0, 0, kSize[1], kSize[1], GLColor::red);
}

// Test resolving into bigger framebuffer.
TEST_P(BlitFramebufferTest, ResolveIntoBiggerFramebuffer)
{
    constexpr std::array<GLuint, 2> kSize = {32, 40};
    glViewport(0, 0, kSize[0], kSize[0]);

    std::array<GLRenderbuffer, 2> rbo;
    std::array<GLFramebuffer, 2> fbo;

    for (int i = 0; i < 2; ++i)
    {
        glBindRenderbuffer(GL_RENDERBUFFER, rbo[i]);
        if (i == 0)
        {
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, kSize[i], kSize[i]);
        }
        else
        {
            glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kSize[i], kSize[i]);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, fbo[i]);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo[i]);
    }

    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());
    glUseProgram(program);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo[0]);
    drawQuad(program, essl1_shaders::PositionAttrib(), 0.3f);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo[1]);
    glBlitFramebuffer(0, 0, kSize[1], kSize[1], 0, 0, kSize[1], kSize[1], GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[1]);
    EXPECT_PIXEL_RECT_EQ(0, 0, kSize[0], kSize[0], GLColor::red);
}

// Test resolving into a rotated framebuffer
TEST_P(BlitFramebufferTest, ResolveWithRotation)
{
    const GLint w = getWindowWidth();
    const GLint h = getWindowHeight();

    glViewport(0, 0, w, h);

    GLRenderbuffer rbo;
    GLFramebuffer fbo;

    glBindRenderbuffer(GL_RENDERBUFFER, rbo);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo);

    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Passthrough(), essl1_shaders::fs::Checkered());
    glUseProgram(program);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    drawQuad(program, essl1_shaders::PositionAttrib(), 0.3f);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    EXPECT_PIXEL_RECT_EQ(0, 0, w / 2, h / 2, GLColor::red);
    EXPECT_PIXEL_RECT_EQ(w / 2, 0, w / 2, h / 2, GLColor::blue);
    EXPECT_PIXEL_RECT_EQ(0, h / 2, w / 2, h / 2, GLColor::green);
    EXPECT_PIXEL_RECT_EQ(w / 2, h / 2, w / 2, h / 2, GLColor::yellow);
}

// Test blitting a 3D texture to a 3D texture
TEST_P(BlitFramebufferTest, Blit3D)
{
    test3DBlit(GL_TEXTURE_3D, GL_TEXTURE_3D);
}

// Test blitting a 2D array texture to a 2D array texture
TEST_P(BlitFramebufferTest, Blit2DArray)
{
    test3DBlit(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_2D_ARRAY);
}

// Test blitting a 3D texture to a 2D array texture
TEST_P(BlitFramebufferTest, Blit3DTo2DArray)
{
    test3DBlit(GL_TEXTURE_3D, GL_TEXTURE_2D_ARRAY);
}

// Test blitting a 2D array texture to a 3D texture
TEST_P(BlitFramebufferTest, Blit2DArrayTo3D)
{
    test3DBlit(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_3D);
}

// Test blitting a multi-level 3D texture to 2D textures of various sizes.
TEST_P(BlitFramebufferTest, Blit3DScaled)
{
    constexpr uint32_t kWidth  = 33;
    constexpr uint32_t kHeight = 44;
    constexpr uint32_t kDepth  = 17;

    const std::vector<GLColor> kLevel0Data(kWidth * kHeight * kDepth, GLColor::red);
    const std::vector<GLColor> kLevel1Data(kWidth * kHeight * kDepth / 8, GLColor::green);
    const std::vector<GLColor> kLevel2Data(kWidth * kHeight * kDepth / 64, GLColor::blue);
    const std::vector<GLColor> kLevel1Slice1Data(kWidth * kHeight / 4, GLColor::yellow);

    GLTexture src;
    glBindTexture(GL_TEXTURE_3D, src);
    glTexStorage3D(GL_TEXTURE_3D, 3, GL_RGBA8, kWidth, kHeight, kDepth);
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, kWidth, kHeight, kDepth, GL_RGBA, GL_UNSIGNED_BYTE,
                    kLevel0Data.data());
    glTexSubImage3D(GL_TEXTURE_3D, 1, 0, 0, 0, kWidth >> 1, kHeight >> 1, kDepth >> 1, GL_RGBA,
                    GL_UNSIGNED_BYTE, kLevel1Data.data());
    glTexSubImage3D(GL_TEXTURE_3D, 2, 0, 0, 0, kWidth >> 2, kHeight >> 2, kDepth >> 2, GL_RGBA,
                    GL_UNSIGNED_BYTE, kLevel2Data.data());
    glTexSubImage3D(GL_TEXTURE_3D, 1, 0, 0, 1, kWidth >> 1, kHeight >> 1, 1, GL_RGBA,
                    GL_UNSIGNED_BYTE, kLevel1Slice1Data.data());

    std::array<GLTexture, 3> dst;
    for (uint32_t i = 0; i < dst.size(); ++i)
    {
        glBindTexture(GL_TEXTURE_2D, dst[i]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kWidth >> i, kHeight >> i);
    }

    GLFramebuffer srcFBO;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
    glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, src, 1, 1);

    GLFramebuffer dstFBO;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFBO);

    for (uint32_t i = 0; i < dst.size(); ++i)
    {
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst[i], 0);
        ASSERT_GL_NO_ERROR();

        glBlitFramebuffer(0, 0, kWidth >> 1, kHeight >> 1, 0, 0, kWidth >> i, kHeight >> i,
                          GL_COLOR_BUFFER_BIT, GL_LINEAR);
    }
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFBO);
    for (uint32_t i = 0; i < dst.size(); ++i)
    {
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst[i], 0);
        ASSERT_GL_NO_ERROR();

        EXPECT_PIXEL_RECT_EQ(0, 0, kWidth >> i, kHeight >> i, kLevel1Slice1Data[0]);
    }
    ASSERT_GL_NO_ERROR();
}

// Test blitting a multi-level 2D array texture to 2D textures of various sizes.
TEST_P(BlitFramebufferTest, Blit2DArrayScaled)
{
    constexpr uint32_t kWidth  = 33;
    constexpr uint32_t kHeight = 44;
    constexpr uint32_t kLayers = 5;

    const std::vector<GLColor> kLevel0Data(kWidth * kHeight * kLayers, GLColor::red);
    const std::vector<GLColor> kLevel1Data(kWidth * kHeight * kLayers / 4, GLColor::green);
    const std::vector<GLColor> kLevel2Data(kWidth * kHeight * kLayers / 16, GLColor::blue);
    const std::vector<GLColor> kLevel1Slice1Data(kWidth * kHeight / 4, GLColor::yellow);

    GLTexture src;
    glBindTexture(GL_TEXTURE_2D_ARRAY, src);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 3, GL_RGBA8, kWidth, kHeight, kLayers);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, kWidth, kHeight, kLayers, GL_RGBA,
                    GL_UNSIGNED_BYTE, kLevel0Data.data());
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 1, 0, 0, 0, kWidth >> 1, kHeight >> 1, kLayers, GL_RGBA,
                    GL_UNSIGNED_BYTE, kLevel1Data.data());
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 2, 0, 0, 0, kWidth >> 2, kHeight >> 2, kLayers, GL_RGBA,
                    GL_UNSIGNED_BYTE, kLevel2Data.data());
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 1, 0, 0, 1, kWidth >> 1, kHeight >> 1, 1, GL_RGBA,
                    GL_UNSIGNED_BYTE, kLevel1Slice1Data.data());

    std::array<GLTexture, 3> dst;
    for (uint32_t i = 0; i < dst.size(); ++i)
    {
        glBindTexture(GL_TEXTURE_2D, dst[i]);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kWidth >> i, kHeight >> i);
    }

    GLFramebuffer srcFBO;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
    glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, src, 1, 1);

    GLFramebuffer dstFBO;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFBO);

    for (uint32_t i = 0; i < dst.size(); ++i)
    {
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst[i], 0);
        ASSERT_GL_NO_ERROR();

        glBlitFramebuffer(0, 0, kWidth >> 1, kHeight >> 1, 0, 0, kWidth >> i, kHeight >> i,
                          GL_COLOR_BUFFER_BIT, GL_LINEAR);
    }
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFBO);
    for (uint32_t i = 0; i < dst.size(); ++i)
    {
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst[i], 0);
        ASSERT_GL_NO_ERROR();

        EXPECT_PIXEL_RECT_EQ(0, 0, kWidth >> i, kHeight >> i, kLevel1Slice1Data[0]);
    }
    ASSERT_GL_NO_ERROR();
}

// Test blitting stencil from each face and mip level of a depth-stencil cube map texture.
// Regression test for crbug.com/577571797.
TEST_P(BlitFramebufferTest, BlitFromDepthStencilCubeMapFaces)
{
    constexpr GLsizei kSize                           = 19;
    constexpr GLint kLevels                           = 3;
    constexpr std::array<GLint, 6> kFaceStencilValues = {161, 162, 163, 164, 165, 123};

    GLTexture srcCube;
    glBindTexture(GL_TEXTURE_CUBE_MAP, srcCube);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, kLevels, GL_DEPTH24_STENCIL8, kSize, kSize);
    ASSERT_GL_NO_ERROR();

    GLFramebuffer srcFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    for (GLint level = 0; level < kLevels; ++level)
    {
        for (size_t face = 0; face < 6; ++face)
        {
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                                   GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(face),
                                   srcCube, level);
            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
            glClearStencil(kFaceStencilValues[face] + level);
            glClear(GL_STENCIL_BUFFER_BIT);
        }
    }
    ASSERT_GL_NO_ERROR();

    GLTexture dstColor;
    glBindTexture(GL_TEXTURE_2D, dstColor);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kSize, kSize);

    GLRenderbuffer dstStencil;
    glBindRenderbuffer(GL_RENDERBUFFER, dstStencil);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, kSize, kSize);

    GLFramebuffer dstFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstColor, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              dstStencil);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    ANGLE_GL_PROGRAM(drawGreen, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());

    for (GLint level = 0; level < kLevels; ++level)
    {
        GLsizei levelSize = std::max(1, kSize >> level);
        glViewport(0, 0, levelSize, levelSize);

        for (size_t face = 0; face < 6; ++face)
        {
            SCOPED_TRACE(testing::Message() << "level=" << level << " face=" << face);

            glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
            glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                                   GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(face),
                                   srcCube, level);
            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_READ_FRAMEBUFFER);

            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFBO);
            glDisable(GL_STENCIL_TEST);
            glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
            glClearStencil(0);
            glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

            glBlitFramebuffer(0, 0, levelSize, levelSize, 0, 0, levelSize, levelSize,
                              GL_STENCIL_BUFFER_BIT, GL_NEAREST);
            ASSERT_GL_NO_ERROR();

            glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
            glEnable(GL_STENCIL_TEST);
            glStencilFunc(GL_EQUAL, kFaceStencilValues[face] + level, 0xFF);
            glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
            drawQuad(drawGreen, essl1_shaders::PositionAttrib(), 0.0f);
            ASSERT_GL_NO_ERROR();

            EXPECT_PIXEL_RECT_EQ(0, 0, levelSize, levelSize, GLColor::green);
        }
    }
}

// Test that blitting stencil to a single face of a depth/stencil cube map works as expected.
// Regression test for crbug.com/577571797.
TEST_P(BlitFramebufferTest, BlitToDepthStencilCubeMapSingleFace)
{
    constexpr GLsizei kSize     = 19;
    constexpr GLint kStencilVal = 0x5A;

    GLRenderbuffer srcStencil;
    glBindRenderbuffer(GL_RENDERBUFFER, srcStencil);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, kSize, kSize);

    GLFramebuffer srcFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              srcStencil);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    glClearStencil(kStencilVal);
    glClearDepthf(1.0f);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    ASSERT_GL_NO_ERROR();

    GLTexture dstColor;
    glBindTexture(GL_TEXTURE_2D, dstColor);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kSize, kSize);

    GLTexture dstCube;
    glBindTexture(GL_TEXTURE_CUBE_MAP, dstCube);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, 1, GL_DEPTH24_STENCIL8, kSize, kSize);
    ASSERT_GL_NO_ERROR();

    GLFramebuffer dstFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstColor, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                           GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, dstCube, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFBO);
    glBlitFramebuffer(0, 0, kSize, kSize, 0, 0, kSize, kSize, GL_STENCIL_BUFFER_BIT, GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
    glViewport(0, 0, kSize, kSize);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_EQUAL, kStencilVal, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);

    ANGLE_GL_PROGRAM(drawGreen, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());
    drawQuad(drawGreen, essl1_shaders::PositionAttrib(), 0.0f);
    ASSERT_GL_NO_ERROR();

    EXPECT_PIXEL_RECT_EQ(0, 0, kSize, kSize, GLColor::green);
}

// Test blitting color from each face of a color cube map texture.
// Regression test for crbug.com/577571797.
TEST_P(BlitFramebufferTest, BlitFromColorCubeMapFaces)
{
    constexpr GLsizei kSize                  = 19;
    const std::array<GLColor, 6> kFaceColors = {GLColor::red,    GLColor::green,   GLColor::blue,
                                                GLColor::yellow, GLColor::magenta, GLColor::cyan};

    GLTexture srcCube;
    glBindTexture(GL_TEXTURE_CUBE_MAP, srcCube);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, 1, GL_RGBA8, kSize, kSize);
    ASSERT_GL_NO_ERROR();

    GLFramebuffer srcFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    for (size_t face = 0; face < 6; ++face)
    {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(face), srcCube,
                               0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        Vector4 clearColor = kFaceColors[face].toNormalizedVector();
        glClearColor(clearColor.x(), clearColor.y(), clearColor.z(), clearColor.w());
        glClear(GL_COLOR_BUFFER_BIT);
    }
    ASSERT_GL_NO_ERROR();

    GLTexture dstColor;
    glBindTexture(GL_TEXTURE_2D, dstColor);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kSize, kSize);

    GLFramebuffer dstFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstColor, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    for (size_t face = 0; face < 6; ++face)
    {
        SCOPED_TRACE(testing::Message() << "face=" << face);

        glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(face), srcCube,
                               0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_READ_FRAMEBUFFER);

        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFBO);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        glBlitFramebuffer(0, 0, kSize, kSize, 0, 0, kSize, kSize, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        ASSERT_GL_NO_ERROR();

        glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFBO);
        EXPECT_PIXEL_RECT_EQ(0, 0, kSize, kSize, kFaceColors[face]);
    }
}

// Test blitting depth from each face and mip level of a depth cube map texture.
// Regression test for crbug.com/577571797.
TEST_P(BlitFramebufferTest, BlitFromDepthCubeMapFaces)
{
    constexpr GLsizei kSize                         = 19;
    constexpr GLint kLevels                         = 3;
    constexpr std::array<GLfloat, 6> kFaceDepthVals = {0.1f, 0.25f, 0.4f, 0.55f, 0.7f, 0.85f};

    GLTexture srcCube;
    glBindTexture(GL_TEXTURE_CUBE_MAP, srcCube);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, kLevels, GL_DEPTH_COMPONENT24, kSize, kSize);
    ASSERT_GL_NO_ERROR();

    GLFramebuffer srcFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    for (GLint level = 0; level < kLevels; ++level)
    {
        for (size_t face = 0; face < 6; ++face)
        {
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                   GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(face),
                                   srcCube, level);
            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
            glClearDepthf(kFaceDepthVals[face]);
            glClear(GL_DEPTH_BUFFER_BIT);
        }
    }
    ASSERT_GL_NO_ERROR();

    GLTexture dstColor;
    glBindTexture(GL_TEXTURE_2D, dstColor);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, kSize, kSize);

    GLRenderbuffer dstDepth;
    glBindRenderbuffer(GL_RENDERBUFFER, dstDepth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, kSize, kSize);

    GLFramebuffer dstFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstColor, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, dstDepth);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    ANGLE_GL_PROGRAM(drawGreen, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());
    ANGLE_GL_PROGRAM(drawRed, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());

    for (GLint level = 0; level < kLevels; ++level)
    {
        GLsizei levelSize = std::max(1, kSize >> level);
        glViewport(0, 0, levelSize, levelSize);

        for (size_t face = 0; face < 6; ++face)
        {
            SCOPED_TRACE(testing::Message() << "level=" << level << " face=" << face);

            glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
            glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                   GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(face),
                                   srcCube, level);
            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_READ_FRAMEBUFFER);

            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFBO);
            glDisable(GL_DEPTH_TEST);
            glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
            glClearDepthf(1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            glBlitFramebuffer(0, 0, levelSize, levelSize, 0, 0, levelSize, levelSize,
                              GL_DEPTH_BUFFER_BIT, GL_NEAREST);
            ASSERT_GL_NO_ERROR();

            glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_FALSE);

            // Pass (draw green) if stored depth > kFaceDepthVals[face] - 0.05:
            // incoming (expected - 0.05) < stored.
            glDepthFunc(GL_LESS);
            drawQuad(drawGreen, essl1_shaders::PositionAttrib(),
                     (kFaceDepthVals[face] - 0.05f) * 2.0f - 1.0f);

            // Fail (do not draw red) if stored depth < kFaceDepthVals[face] + 0.05:
            // incoming (expected + 0.05) < stored.
            glDepthFunc(GL_LESS);
            drawQuad(drawRed, essl1_shaders::PositionAttrib(),
                     (kFaceDepthVals[face] + 0.05f) * 2.0f - 1.0f);

            glDepthMask(GL_TRUE);
            ASSERT_GL_NO_ERROR();

            EXPECT_PIXEL_RECT_EQ(0, 0, levelSize, levelSize, GLColor::green);
        }
    }
}

// The corners of a blit rectangle, in the order of the glBlitFramebuffer arguments.
struct BlitCorners
{
    GLint x0;
    GLint y0;
    GLint x1;
    GLint y1;
};

struct BlitCase
{
    BlitCorners src;
    BlitCorners dst;
};

// The source of the blit cases below is 12x9 pixels and the destination is 32x24 pixels.
constexpr GLsizei kBlitPatternWidth  = 12;
constexpr GLsizei kBlitPatternHeight = 9;
constexpr GLsizei kBlitTargetWidth   = 32;
constexpr GLsizei kBlitTargetHeight  = 24;

constexpr BlitCase kScaledBlitCases[] = {
    // Magnify by 2.
    {{1, 1, 9, 7}, {4, 2, 20, 14}},
    // Minify by 3.
    {{0, 0, 12, 9}, {5, 5, 9, 8}},
    // Magnify by 2, with the destination flipped in x.
    {{1, 1, 9, 7}, {20, 2, 4, 14}},
    // Magnify by 2, with the source flipped in y.
    {{1, 7, 9, 1}, {4, 2, 20, 14}},
    // Magnify by 3 in x and 2 in y, with the destination flipped in both.
    {{2, 1, 7, 8}, {30, 23, 15, 9}},
    // As above, with the source flipped instead.
    {{7, 8, 2, 1}, {15, 9, 30, 23}},
};

constexpr BlitCase kClippedBlitCases[] = {
    // The source starts outside the read framebuffer.
    {{-2, -3, 6, 5}, {2, 2, 18, 18}},
    // The source ends outside the read framebuffer.
    {{6, 5, 14, 12}, {4, 4, 20, 18}},
    // As the first case, with the destination flipped.
    {{-2, -3, 6, 5}, {18, 18, 2, 2}},
    // The destination is partly outside the draw framebuffer.
    {{2, 1, 10, 8}, {-8, 10, 24, 31}},
    // Both are partly outside, and flipped.
    {{-4, 10, 8, -2}, {28, -6, 4, 30}},
};

// Returns floor(src0 + (dst + 0.5 - dst0) * (src1 - src0) / (dst1 - dst0)), the source pixel of
// destination pixel dst for GL_NEAREST, computed exactly. It doesn't overflow for destination
// pixels in the destination rectangle, for rectangles whose extents fit in a GLint.
int64_t NearestBlitSourcePixel(int64_t dst, int64_t src0, int64_t src1, int64_t dst0, int64_t dst1)
{
    int64_t numerator   = (2 * (dst - dst0) + 1) * (src1 - src0);
    int64_t denominator = 2 * (dst1 - dst0);
    if (denominator < 0)
    {
        numerator   = -numerator;
        denominator = -denominator;
    }
    int64_t quotient = numerator / denominator;
    if (quotient * denominator > numerator)
    {
        --quotient;
    }
    return src0 + quotient;
}

// Returns whether a blit writes destination pixel (x, y), and its GL_NEAREST source pixel. The
// pixel is written if it is in the destination rectangle and the scissor and its source pixel is in
// the read framebuffer (OpenGL ES 3.0 specification, section 4.3.3). GL_LINEAR blits are expected
// to write the same pixels: the specification doesn't say which pixels near the edges of the read
// framebuffer GL_LINEAR writes, and writing those of GL_NEAREST is a reasonable choice.
bool GetBlitSourcePixel(GLint x,
                        GLint y,
                        GLsizei srcWidth,
                        GLsizei srcHeight,
                        const BlitCase &blit,
                        const BlitCorners *scissor,
                        GLint *srcXOut,
                        GLint *srcYOut)
{
    if (x < std::min(blit.dst.x0, blit.dst.x1) || x >= std::max(blit.dst.x0, blit.dst.x1) ||
        y < std::min(blit.dst.y0, blit.dst.y1) || y >= std::max(blit.dst.y0, blit.dst.y1))
    {
        return false;
    }
    if (scissor && (x < scissor->x0 || x >= scissor->x1 || y < scissor->y0 || y >= scissor->y1))
    {
        return false;
    }
    const int64_t srcX =
        NearestBlitSourcePixel(x, blit.src.x0, blit.src.x1, blit.dst.x0, blit.dst.x1);
    const int64_t srcY =
        NearestBlitSourcePixel(y, blit.src.y0, blit.src.y1, blit.dst.y0, blit.dst.y1);
    if (srcX < 0 || srcX >= srcWidth || srcY < 0 || srcY >= srcHeight)
    {
        return false;
    }
    *srcXOut = static_cast<GLint>(srcX);
    *srcYOut = static_cast<GLint>(srcY);
    return true;
}

// Computes the result of a GL_NEAREST blit on the CPU. Destination pixels whose source pixel is
// outside the source image are left untouched (OpenGL ES 3.0 specification, section 4.3.3).
template <typename T>
std::vector<T> ReferenceNearestBlit(const std::vector<T> &src,
                                    GLsizei srcWidth,
                                    GLsizei srcHeight,
                                    const std::vector<T> &dst,
                                    GLsizei dstWidth,
                                    GLsizei dstHeight,
                                    const BlitCase &blit,
                                    const BlitCorners *scissor)
{
    std::vector<T> result = dst;
    for (GLint y = 0; y < dstHeight; ++y)
    {
        for (GLint x = 0; x < dstWidth; ++x)
        {
            GLint srcX, srcY;
            if (GetBlitSourcePixel(x, y, srcWidth, srcHeight, blit, scissor, &srcX, &srcY))
            {
                result[y * dstWidth + x] = src[srcY * srcWidth + srcX];
            }
        }
    }
    return result;
}

// Computes the result of a GL_LINEAR blit on the CPU, writing the pixels that ReferenceNearestBlit
// writes. Sampling outside the source image is as with CLAMP_TO_EDGE, and in an axis in which the
// blit doesn't scale, the sample point is a texel center, so that no filtering is applied (OpenGL
// ES 3.0 specification, section 4.3.3).
std::vector<GLColor> ReferenceLinearBlit(const std::vector<GLColor> &src,
                                         GLsizei srcWidth,
                                         GLsizei srcHeight,
                                         const std::vector<GLColor> &dst,
                                         GLsizei dstWidth,
                                         GLsizei dstHeight,
                                         const BlitCase &blit,
                                         const BlitCorners *scissor = nullptr)
{
    const double scaleX = static_cast<double>(int64_t(blit.src.x1) - blit.src.x0) /
                          (int64_t(blit.dst.x1) - blit.dst.x0);
    const double scaleY = static_cast<double>(int64_t(blit.src.y1) - blit.src.y0) /
                          (int64_t(blit.dst.y1) - blit.dst.y0);

    auto texel = [&](int64_t x, int64_t y) {
        return src[std::clamp<int64_t>(y, 0, srcHeight - 1) * srcWidth +
                   std::clamp<int64_t>(x, 0, srcWidth - 1)];
    };

    std::vector<GLColor> result = dst;
    for (GLint y = 0; y < dstHeight; ++y)
    {
        for (GLint x = 0; x < dstWidth; ++x)
        {
            GLint srcX, srcY;
            if (!GetBlitSourcePixel(x, y, srcWidth, srcHeight, blit, scissor, &srcX, &srcY))
            {
                continue;
            }
            const double u   = blit.src.x0 + (x + 0.5 - blit.dst.x0) * scaleX - 0.5;
            const double v   = blit.src.y0 + (y + 0.5 - blit.dst.y0) * scaleY - 0.5;
            const int64_t u0 = static_cast<int64_t>(std::floor(u));
            const int64_t v0 = static_cast<int64_t>(std::floor(v));
            const double fu  = u - u0;
            const double fv  = v - v0;
            GLColor color;
            for (size_t c = 0; c < 4; ++c)
            {
                const double top = texel(u0, v0)[c] * (1 - fu) + texel(u0 + 1, v0)[c] * fu;
                const double bottom =
                    texel(u0, v0 + 1)[c] * (1 - fu) + texel(u0 + 1, v0 + 1)[c] * fu;
                color[c] = static_cast<GLubyte>(std::round(top * (1 - fv) + bottom * fv));
            }
            result[y * dstWidth + x] = color;
        }
    }
    return result;
}

std::ostream &operator<<(std::ostream &ostream, const BlitCorners &corners)
{
    return ostream << "(" << corners.x0 << ", " << corners.y0 << ")-(" << corners.x1 << ", "
                   << corners.y1 << ")";
}

std::ostream &operator<<(std::ostream &ostream, const BlitCase &blit)
{
    return ostream << "blit " << blit.src << " to " << blit.dst;
}

std::string BlitPixelToString(const GLColor &color)
{
    std::stringstream result;
    result << color;
    return result.str();
}

template <typename T>
std::string BlitPixelToString(const GLColorT<T> &color)
{
    std::stringstream result;
    result << "(" << color.R << ", " << color.G << ", " << color.B << ", " << color.A << ")";
    return result.str();
}

template <typename T>
void ExpectBlitPixelsEqual(const std::vector<T> &expected,
                           const std::vector<T> &actual,
                           GLsizei width,
                           const std::string &label)
{
    ASSERT_EQ(expected.size(), actual.size());
    size_t mismatches = 0;
    for (size_t i = 0; i < expected.size(); ++i)
    {
        if (!(expected[i] == actual[i]))
        {
            if (mismatches < 4)
            {
                ADD_FAILURE() << label << ": pixel (" << i % width << ", " << i / width << ") is "
                              << BlitPixelToString(actual[i]) << ", expected "
                              << BlitPixelToString(expected[i]);
            }
            ++mismatches;
        }
    }
    EXPECT_EQ(0u, mismatches) << label;
}

// Expects the channels of the pixels to differ by at most tolerance.
void ExpectBlitPixelsNear(const std::vector<GLColor> &expected,
                          const std::vector<GLColor> &actual,
                          GLsizei width,
                          int tolerance,
                          const std::string &label)
{
    ASSERT_EQ(expected.size(), actual.size());
    size_t mismatches = 0;
    for (size_t i = 0; i < expected.size(); ++i)
    {
        bool near = true;
        for (size_t c = 0; c < 4; ++c)
        {
            near = near && std::abs(int(expected[i][c]) - int(actual[i][c])) <= tolerance;
        }
        if (!near)
        {
            if (mismatches < 4)
            {
                ADD_FAILURE() << label << ": pixel (" << i % width << ", " << i / width << ") is "
                              << actual[i] << ", expected " << expected[i] << " within "
                              << tolerance;
            }
            ++mismatches;
        }
    }
    EXPECT_EQ(0u, mismatches) << label;
}

GLColor MakeBlitPatternColor(GLint x, GLint y)
{
    return MakeGLColor(x * 20 + 10, y * 25 + 5, (x * 7 + y * 13) % 256, 255);
}

std::vector<GLColor> MakeBlitPattern(GLsizei width, GLsizei height)
{
    std::vector<GLColor> pattern(width * height);
    for (GLint y = 0; y < height; ++y)
    {
        for (GLint x = 0; x < width; ++x)
        {
            pattern[y * width + x] = MakeBlitPatternColor(x, y);
        }
    }
    return pattern;
}

std::vector<GLColor> ReadBlitPixels(GLsizei width, GLsizei height)
{
    std::vector<GLColor> pixels(width * height);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    return pixels;
}

// Attaches a texture with the given contents to the framebuffer bound to GL_FRAMEBUFFER.
void AttachBlitPatternTexture(GLuint texture,
                              GLenum internalFormat,
                              GLenum format,
                              GLenum type,
                              GLsizei width,
                              GLsizei height,
                              const void *data)
{
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexStorage2D(GL_TEXTURE_2D, 1, internalFormat, width, height);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, format, type, data);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
}

// A smooth pattern, for checking GL_LINEAR values.
std::vector<GLColor> MakeBlitGradient(GLsizei width, GLsizei height)
{
    std::vector<GLColor> gradient(width * height);
    for (GLint y = 0; y < height; ++y)
    {
        for (GLint x = 0; x < width; ++x)
        {
            gradient[y * width + x] =
                MakeGLColor(x * 255 / std::max(width - 1, 1), y * 255 / std::max(height - 1, 1),
                            255 - (x + y) * 255 / std::max(width + height - 2, 1), 255);
        }
    }
    return gradient;
}

// Fills the default framebuffer with an image of its size.
void FillDefaultFramebuffer(const std::vector<GLColor> &pixels, GLsizei width, GLsizei height)
{
    GLFramebuffer fbo;
    GLTexture texture;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    AttachBlitPatternTexture(texture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, width, height,
                             pixels.data());
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    ASSERT_GL_NO_ERROR();
    ASSERT_EQ(pixels, ReadBlitPixels(width, height));
}

constexpr GLColor kBlitClearColor(0x11, 0x22, 0x33, 0xFF);

// Clears dstFramebuffer to kBlitClearColor, blits to it from srcFramebuffer, whose read buffer
// holds src, and compares the result with the CPU reference. GL_LINEAR blits may differ from the
// reference by one, except for blits that don't scale, which must be exact.
void ExpectBlitMatchesReference(GLuint srcFramebuffer,
                                const std::vector<GLColor> &src,
                                GLsizei srcWidth,
                                GLsizei srcHeight,
                                GLuint dstFramebuffer,
                                GLsizei dstWidth,
                                GLsizei dstHeight,
                                const BlitCase &blit,
                                GLenum filter,
                                const BlitCorners *scissor,
                                const std::string &label)
{
    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(kBlitClearColor.R / 255.0f, kBlitClearColor.G / 255.0f, kBlitClearColor.B / 255.0f,
                 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (scissor)
    {
        glEnable(GL_SCISSOR_TEST);
        glScissor(scissor->x0, scissor->y0, scissor->x1 - scissor->x0, scissor->y1 - scissor->y0);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
    glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0, blit.dst.y0,
                      blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT, filter);
    glDisable(GL_SCISSOR_TEST);
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFramebuffer);
    const std::vector<GLColor> cleared(dstWidth * dstHeight, kBlitClearColor);
    const std::vector<GLColor> actual = ReadBlitPixels(dstWidth, dstHeight);
    std::stringstream fullLabel;
    fullLabel << label << ": " << blit << (scissor ? " with scissor" : "")
              << (filter == GL_LINEAR ? " with GL_LINEAR" : "");
    if (filter == GL_NEAREST)
    {
        ExpectBlitPixelsEqual(ReferenceNearestBlit(src, srcWidth, srcHeight, cleared, dstWidth,
                                                   dstHeight, blit, scissor),
                              actual, dstWidth, fullLabel.str());
        return;
    }
    const bool unscaled = std::abs(int64_t(blit.src.x1) - blit.src.x0) ==
                              std::abs(int64_t(blit.dst.x1) - blit.dst.x0) &&
                          std::abs(int64_t(blit.src.y1) - blit.src.y0) ==
                              std::abs(int64_t(blit.dst.y1) - blit.dst.y0);
    ExpectBlitPixelsNear(
        ReferenceLinearBlit(src, srcWidth, srcHeight, cleared, dstWidth, dstHeight, blit, scissor),
        actual, dstWidth, unscaled ? 0 : 1, fullLabel.str());
}

// Test scaled and flipped blits whose source or destination is partly outside the framebuffers, to
// a user and to the default framebuffer, with and without the scissor test. Destination pixels
// whose source pixel is outside the read framebuffer must not be written.
TEST_P(BlitFramebufferTest, ScaledBlitsClipToFramebuffers)
{
    const std::vector<GLColor> pattern = MakeBlitPattern(kBlitPatternWidth, kBlitPatternHeight);

    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kBlitPatternWidth,
                             kBlitPatternHeight, pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kBlitTargetWidth, kBlitTargetHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    const GLColor clearColor(0x11, 0x22, 0x33, 0xFF);
    constexpr BlitCorners kScissor = {6, 4, 25, 11};
    std::vector<BlitCase> cases(std::begin(kScaledBlitCases), std::end(kScaledBlitCases));
    cases.insert(cases.end(), std::begin(kClippedBlitCases), std::end(kClippedBlitCases));

    for (bool toDefaultFramebuffer : {false, true})
    {
        const GLuint dstFramebuffer = toDefaultFramebuffer ? 0 : dstFBO.get();
        const GLsizei dstWidth      = toDefaultFramebuffer ? getWindowWidth() : kBlitTargetWidth;
        const GLsizei dstHeight     = toDefaultFramebuffer ? getWindowHeight() : kBlitTargetHeight;
        const std::vector<GLColor> cleared(dstWidth * dstHeight, clearColor);

        for (GLenum filter : {GL_NEAREST, GL_LINEAR})
        {
            for (bool scissored : {false, true})
            {
                for (const BlitCase &blit : cases)
                {
                    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
                    glDisable(GL_SCISSOR_TEST);
                    glClearColor(clearColor.R / 255.0f, clearColor.G / 255.0f,
                                 clearColor.B / 255.0f, 1.0f);
                    glClear(GL_COLOR_BUFFER_BIT);

                    if (scissored)
                    {
                        glEnable(GL_SCISSOR_TEST);
                        glScissor(kScissor.x0, kScissor.y0, kScissor.x1 - kScissor.x0,
                                  kScissor.y1 - kScissor.y0);
                    }
                    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
                    glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1,
                                      blit.dst.x0, blit.dst.y0, blit.dst.x1, blit.dst.y1,
                                      GL_COLOR_BUFFER_BIT, filter);
                    glDisable(GL_SCISSOR_TEST);
                    ASSERT_GL_NO_ERROR();

                    glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFramebuffer);
                    const std::vector<GLColor> expected = ReferenceNearestBlit(
                        pattern, kBlitPatternWidth, kBlitPatternHeight, cleared, dstWidth,
                        dstHeight, blit, scissored ? &kScissor : nullptr);
                    const std::vector<GLColor> actual = ReadBlitPixels(dstWidth, dstHeight);
                    std::stringstream label;
                    label << blit << (toDefaultFramebuffer ? " to the default framebuffer" : "")
                          << (scissored ? " with scissor" : "")
                          << (filter == GL_LINEAR ? " with GL_LINEAR" : "");
                    if (filter == GL_NEAREST)
                    {
                        ExpectBlitPixelsEqual(expected, actual, dstWidth, label.str());
                        continue;
                    }
                    // With GL_LINEAR, check only which pixels are written. The specification
                    // doesn't require them to be those of GL_NEAREST, but it is a reasonable
                    // choice.
                    size_t mismatches = 0;
                    for (size_t i = 0; i < expected.size(); ++i)
                    {
                        if ((expected[i] == clearColor) != (actual[i] == clearColor) &&
                            mismatches++ < 4)
                        {
                            ADD_FAILURE() << label.str() << ": pixel (" << i % dstWidth << ", "
                                          << i / dstWidth << ") is " << actual[i] << ", expected "
                                          << expected[i];
                        }
                    }
                    EXPECT_EQ(0u, mismatches) << label.str();
                }
            }
        }
    }
}

// Test scaled, flipped and clipped blits between integer formats of different sizes.
TEST_P(BlitFramebufferTest, ScaledBlitsBetweenIntegerFormats)
{
    std::vector<GLColor32UI> patternUI(kBlitPatternWidth * kBlitPatternHeight);
    std::vector<GLColor32I> patternI(kBlitPatternWidth * kBlitPatternHeight);
    std::vector<GLubyte> patternUIData;
    std::vector<GLshort> patternIData;
    for (GLint y = 0; y < kBlitPatternHeight; ++y)
    {
        for (GLint x = 0; x < kBlitPatternWidth; ++x)
        {
            const GLColor color                  = MakeBlitPatternColor(x, y);
            patternUI[y * kBlitPatternWidth + x] = GLColor32UI(color.R, color.G, color.B, color.A);
            patternI[y * kBlitPatternWidth + x] =
                GLColor32I(-color.R, color.G - 128, color.B, -1000 - x - y);
            patternUIData.insert(patternUIData.end(), {color.R, color.G, color.B, color.A});
            const GLColor32I &colorI = patternI[y * kBlitPatternWidth + x];
            patternIData.insert(patternIData.end(),
                                {static_cast<GLshort>(colorI.R), static_cast<GLshort>(colorI.G),
                                 static_cast<GLshort>(colorI.B), static_cast<GLshort>(colorI.A)});
        }
    }

    GLFramebuffer srcUIFBO;
    GLTexture srcUITexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcUIFBO);
    AttachBlitPatternTexture(srcUITexture, GL_RGBA8UI, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE,
                             kBlitPatternWidth, kBlitPatternHeight, patternUIData.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer srcIFBO;
    GLTexture srcITexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcIFBO);
    AttachBlitPatternTexture(srcITexture, GL_RGBA16I, GL_RGBA_INTEGER, GL_SHORT, kBlitPatternWidth,
                             kBlitPatternHeight, patternIData.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // The destinations are initialized with uploads.
    const std::vector<GLColor32UI> clearedUI(kBlitTargetWidth * kBlitTargetHeight,
                                             GLColor32UI(7, 8, 9, 10));
    const std::vector<GLColor32I> clearedI(kBlitTargetWidth * kBlitTargetHeight,
                                           GLColor32I(-7, -8, -9, -10));

    GLFramebuffer dstUIFBO;
    GLTexture dstUITexture;
    glBindFramebuffer(GL_FRAMEBUFFER, dstUIFBO);
    glBindTexture(GL_TEXTURE_2D, dstUITexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32UI, kBlitTargetWidth, kBlitTargetHeight);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstUITexture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstIFBO;
    GLTexture dstITexture;
    glBindFramebuffer(GL_FRAMEBUFFER, dstIFBO);
    glBindTexture(GL_TEXTURE_2D, dstITexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32I, kBlitTargetWidth, kBlitTargetHeight);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstITexture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    std::vector<BlitCase> cases(std::begin(kScaledBlitCases), std::end(kScaledBlitCases));
    cases.insert(cases.end(), std::begin(kClippedBlitCases), std::end(kClippedBlitCases));
    for (const BlitCase &blit : cases)
    {
        std::stringstream label;
        label << blit;

        glBindTexture(GL_TEXTURE_2D, dstUITexture);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kBlitTargetWidth, kBlitTargetHeight,
                        GL_RGBA_INTEGER, GL_UNSIGNED_INT, clearedUI.data());
        glBindFramebuffer(GL_FRAMEBUFFER, dstUIFBO);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, srcUIFBO);
        glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0,
                          blit.dst.y0, blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        ASSERT_GL_NO_ERROR();
        glBindFramebuffer(GL_READ_FRAMEBUFFER, dstUIFBO);
        std::vector<GLColor32UI> actualUI(kBlitTargetWidth * kBlitTargetHeight);
        glReadPixels(0, 0, kBlitTargetWidth, kBlitTargetHeight, GL_RGBA_INTEGER, GL_UNSIGNED_INT,
                     actualUI.data());
        ExpectBlitPixelsEqual(
            ReferenceNearestBlit(patternUI, kBlitPatternWidth, kBlitPatternHeight, clearedUI,
                                 kBlitTargetWidth, kBlitTargetHeight, blit, nullptr),
            actualUI, kBlitTargetWidth, label.str() + " RGBA8UI to RGBA32UI");

        glBindTexture(GL_TEXTURE_2D, dstITexture);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kBlitTargetWidth, kBlitTargetHeight,
                        GL_RGBA_INTEGER, GL_INT, clearedI.data());
        glBindFramebuffer(GL_FRAMEBUFFER, dstIFBO);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, srcIFBO);
        glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0,
                          blit.dst.y0, blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        ASSERT_GL_NO_ERROR();
        glBindFramebuffer(GL_READ_FRAMEBUFFER, dstIFBO);
        std::vector<GLColor32I> actualI(kBlitTargetWidth * kBlitTargetHeight);
        glReadPixels(0, 0, kBlitTargetWidth, kBlitTargetHeight, GL_RGBA_INTEGER, GL_INT,
                     actualI.data());
        ExpectBlitPixelsEqual(
            ReferenceNearestBlit(patternI, kBlitPatternWidth, kBlitPatternHeight, clearedI,
                                 kBlitTargetWidth, kBlitTargetHeight, blit, nullptr),
            actualI, kBlitTargetWidth, label.str() + " RGBA16I to RGBA32I");
    }
}

// Test GL_NEAREST blits whose destination pixel centers map exactly to edges between source
// texels, such as 2:1 minification, where GL_NEAREST takes the texel after the edge, and blits with
// scales that aren't representable as floats. The sources are a texture and the default
// framebuffer, whose rows are stored flipped.
TEST_P(BlitFramebufferTest, NearestBlitsAtTexelEdges)
{
    constexpr GLsizei kPatternSize     = 16;
    constexpr GLsizei kTargetSize      = 48;
    const std::vector<GLColor> pattern = MakeBlitPattern(kPatternSize, kPatternSize);

    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kPatternSize,
                             kPatternSize, pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kTargetSize, kTargetSize);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    constexpr BlitCase kCases[] = {
        // Minify by 2.
        {{0, 0, 12, 8}, {3, 2, 9, 6}},
        // Minify by 2 from an odd offset, flipped.
        {{1, 1, 11, 9}, {28, 20, 23, 16}},
        // Minify by 4 in x and 2 in y.
        {{0, 0, 12, 8}, {20, 10, 23, 14}},
        // Magnify by 2.
        {{2, 1, 8, 7}, {4, 4, 16, 16}},
        // Magnify by 37/6.
        {{0, 0, 6, 6}, {1, 2, 38, 39}},
        // Magnify by 37/6, flipped.
        {{0, 0, 6, 6}, {38, 39, 1, 2}},
        // Magnify by 23/14, from an offset.
        {{1, 2, 15, 16}, {3, 1, 26, 24}},
    };

    const GLColor clearColor(0x11, 0x22, 0x33, 0xFF);
    glClearColor(clearColor.R / 255.0f, clearColor.G / 255.0f, clearColor.B / 255.0f, 1.0f);
    for (bool fromDefaultFramebuffer : {false, true})
    {
        if (fromDefaultFramebuffer)
        {
            // Copy the pattern to the default framebuffer.
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glClear(GL_COLOR_BUFFER_BIT);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
            glBlitFramebuffer(0, 0, kPatternSize, kPatternSize, 0, 0, kPatternSize, kPatternSize,
                              GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
            ASSERT_EQ(pattern, ReadBlitPixels(kPatternSize, kPatternSize));
        }

        // The read framebuffer, the default framebuffer with the pattern in its corner or the
        // pattern.
        const GLsizei srcWidth  = fromDefaultFramebuffer ? getWindowWidth() : kPatternSize;
        const GLsizei srcHeight = fromDefaultFramebuffer ? getWindowHeight() : kPatternSize;
        std::vector<GLColor> src(srcWidth * srcHeight, clearColor);
        for (GLint y = 0; y < kPatternSize; ++y)
        {
            std::copy(pattern.begin() + y * kPatternSize, pattern.begin() + (y + 1) * kPatternSize,
                      src.begin() + y * srcWidth);
        }

        for (bool toDefaultFramebuffer : {false, true})
        {
            if (fromDefaultFramebuffer && toDefaultFramebuffer)
            {
                continue;
            }
            const GLuint srcFramebuffer = fromDefaultFramebuffer ? 0 : srcFBO.get();
            const GLuint dstFramebuffer = toDefaultFramebuffer ? 0 : dstFBO.get();
            const GLsizei dstWidth      = toDefaultFramebuffer ? getWindowWidth() : kTargetSize;
            const GLsizei dstHeight     = toDefaultFramebuffer ? getWindowHeight() : kTargetSize;
            const std::vector<GLColor> cleared(dstWidth * dstHeight, clearColor);

            for (const BlitCase &blit : kCases)
            {
                glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
                glClear(GL_COLOR_BUFFER_BIT);
                glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
                glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0,
                                  blit.dst.y0, blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT,
                                  GL_NEAREST);
                ASSERT_GL_NO_ERROR();

                glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFramebuffer);
                std::stringstream label;
                label << blit << (fromDefaultFramebuffer ? " from the default framebuffer" : "")
                      << (toDefaultFramebuffer ? " to the default framebuffer" : "");
                ExpectBlitPixelsEqual(ReferenceNearestBlit(src, srcWidth, srcHeight, cleared,
                                                           dstWidth, dstHeight, blit, nullptr),
                                      ReadBlitPixels(dstWidth, dstHeight), dstWidth, label.str());
            }
        }
    }
}

// Test blits whose source is partly outside the read framebuffer, where the sample point of a
// destination pixel is exactly on the edge of the read framebuffer: the pixel is written when the
// sample point is on the first edge, and not when it is on the last edge.
TEST_P(BlitFramebufferTest, BlitsWithHalfPixelClipEdges)
{
    constexpr GLsizei kSrcWidth        = 13;
    constexpr GLsizei kSrcHeight       = 11;
    constexpr GLsizei kDstWidth        = 40;
    constexpr GLsizei kDstHeight       = 36;
    const std::vector<GLColor> pattern = MakeBlitPattern(kSrcWidth, kSrcHeight);

    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kSrcWidth, kSrcHeight,
                             pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kDstWidth, kDstHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    constexpr BlitCase kCases[] = {
        // Minify by 2 in x: the sample point of the first pixel is the left edge.
        {{-1, 0, 15, 8}, {0, 0, 8, 4}},
        // Flipped in both, minify by 4/12 in x and 4/7 in y: a sample point is the top edge.
        {{4, 13, 0, 9}, {7, 8, -5, 1}},
        // Minify by 2 in x: the sample point of the last pixel is the right edge.
        {{-2, -1, 14, 11}, {1, 2, 9, 7}},
        // Magnify by 3/2, flipped in x: a sample point is the left edge.
        {{-1, 1, 5, 5}, {9, 2, 0, 8}},
        // Minify by 2 in y: the sample point of a pixel is the bottom edge.
        {{0, -3, 4, 13}, {2, 0, 6, 8}},
        // Minify by 2 in y: the sample point of a pixel is the top edge.
        {{0, 0, 4, 14}, {2, 0, 4, 7}},
    };

    const GLColor clearColor(0x11, 0x22, 0x33, 0xFF);
    glClearColor(clearColor.R / 255.0f, clearColor.G / 255.0f, clearColor.B / 255.0f, 1.0f);
    for (GLenum filter : {GL_NEAREST, GL_LINEAR})
    {
        for (bool toDefaultFramebuffer : {false, true})
        {
            const GLuint dstFramebuffer = toDefaultFramebuffer ? 0 : dstFBO.get();
            const GLsizei dstWidth      = toDefaultFramebuffer ? getWindowWidth() : kDstWidth;
            const GLsizei dstHeight     = toDefaultFramebuffer ? getWindowHeight() : kDstHeight;
            const std::vector<GLColor> cleared(dstWidth * dstHeight, clearColor);

            for (const BlitCase &blit : kCases)
            {
                glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
                glClear(GL_COLOR_BUFFER_BIT);
                glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
                glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0,
                                  blit.dst.y0, blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT,
                                  filter);
                ASSERT_GL_NO_ERROR();

                glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFramebuffer);
                const std::vector<GLColor> expected = ReferenceNearestBlit(
                    pattern, kSrcWidth, kSrcHeight, cleared, dstWidth, dstHeight, blit, nullptr);
                const std::vector<GLColor> actual = ReadBlitPixels(dstWidth, dstHeight);
                std::stringstream label;
                label << blit << (toDefaultFramebuffer ? " to the default framebuffer" : "")
                      << (filter == GL_LINEAR ? " with GL_LINEAR" : "");
                if (filter == GL_NEAREST)
                {
                    ExpectBlitPixelsEqual(expected, actual, dstWidth, label.str());
                    continue;
                }
                // With GL_LINEAR, check only which pixels are written. The specification doesn't
                // require them to be those of GL_NEAREST, but it is a reasonable choice.
                size_t mismatches = 0;
                for (size_t i = 0; i < expected.size(); ++i)
                {
                    if ((expected[i] == clearColor) != (actual[i] == clearColor) &&
                        mismatches++ < 4)
                    {
                        ADD_FAILURE()
                            << label.str() << ": pixel (" << i % dstWidth << ", " << i / dstWidth
                            << ") is " << actual[i] << ", expected " << expected[i];
                    }
                }
                EXPECT_EQ(0u, mismatches) << label.str();
            }
        }
    }
}

// Test same-size blits between two user framebuffers, which can be copies, with the source or the
// destination partly outside its framebuffer, both rectangles reversed in the same axes, and the
// scissor cutting each side of the destination.
TEST_P(BlitFramebufferTest, UnscaledBlitsBetweenUserFramebuffers)
{
    const std::vector<GLColor> pattern = MakeBlitPattern(kBlitPatternWidth, kBlitPatternHeight);

    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kBlitPatternWidth,
                             kBlitPatternHeight, pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kBlitTargetWidth, kBlitTargetHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    constexpr BlitCase kCases[] = {
        // The source is partly outside the read framebuffer.
        {{-3, -2, 9, 7}, {5, 4, 17, 13}},
        // The source is partly outside the far edges of the read framebuffer.
        {{6, 5, 15, 12}, {2, 3, 11, 10}},
        // The destination is partly outside the right and bottom edges of the draw framebuffer.
        {{2, 1, 12, 9}, {25, -3, 35, 5}},
        // The destination is partly outside the left and top edges of the draw framebuffer.
        {{1, 2, 11, 9}, {-4, 20, 6, 27}},
        // Both rectangles are reversed in x.
        {{10, 1, 2, 8}, {20, 4, 12, 11}},
        // Both rectangles are reversed in y, and the destination is partly outside.
        {{1, 8, 11, -1}, {3, 30, 13, 21}},
        // Both rectangles are reversed in both axes, and both are partly outside.
        {{14, 10, -2, -3}, {28, 16, 12, 3}},
    };
    constexpr BlitCorners kScissors[] = {
        // Cuts the left and bottom sides.
        {7, 6, 40, 40},
        // Cuts the right and top sides.
        {0, 0, 15, 10},
        // Cuts all sides.
        {9, 8, 14, 12},
    };

    for (GLenum filter : {GL_NEAREST, GL_LINEAR})
    {
        for (const BlitCase &blit : kCases)
        {
            ExpectBlitMatchesReference(srcFBO, pattern, kBlitPatternWidth, kBlitPatternHeight,
                                       dstFBO, kBlitTargetWidth, kBlitTargetHeight, blit, filter,
                                       nullptr, "unscaled");
            for (const BlitCorners &scissor : kScissors)
            {
                ExpectBlitMatchesReference(srcFBO, pattern, kBlitPatternWidth, kBlitPatternHeight,
                                           dstFBO, kBlitTargetWidth, kBlitTargetHeight, blit,
                                           filter, &scissor, "unscaled");
            }
        }
    }
}

// Test the values that GL_LINEAR blits write: magnified, minified, flipped, scaled in one axis
// only, from and to the default framebuffer, and with the filter reading outside the read
// framebuffer, where it reads as with CLAMP_TO_EDGE. Blits that don't scale must not filter.
TEST_P(BlitFramebufferTest, LinearBlitValues)
{
    const std::vector<GLColor> gradient = MakeBlitGradient(kBlitPatternWidth, kBlitPatternHeight);

    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kBlitPatternWidth,
                             kBlitPatternHeight, gradient.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kBlitTargetWidth, kBlitTargetHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    constexpr BlitCase kCases[] = {
        // Magnify by 2. The filter reads outside the read framebuffer at the edges.
        {{0, 0, 12, 9}, {4, 3, 28, 21}},
        // Magnify by 2, with the destination flipped in both axes.
        {{0, 0, 12, 9}, {28, 21, 4, 3}},
        // Magnify by 2, with the source flipped in both axes.
        {{12, 9, 0, 0}, {4, 3, 28, 21}},
        // Magnify by 3 in x only.
        {{2, 1, 10, 8}, {1, 2, 25, 9}},
        // Minify by 2, where the sample points are between texels.
        {{0, 0, 12, 8}, {3, 2, 9, 6}},
        // Magnify by 2, with the source partly outside the read framebuffer.
        {{-2, -3, 6, 5}, {2, 2, 18, 18}},
        // Magnify by 2, with the source partly outside the far edges of the read framebuffer.
        {{6, 5, 14, 12}, {4, 4, 20, 18}},
        // Same size, flipped in both axes.
        {{0, 0, 12, 9}, {12, 9, 0, 0}},
        // Same size, flipped in y and partly outside.
        {{-3, 2, 9, 11}, {14, 15, 26, 6}},
    };

    const GLsizei windowWidth  = getWindowWidth();
    const GLsizei windowHeight = getWindowHeight();
    for (const BlitCase &blit : kCases)
    {
        ExpectBlitMatchesReference(srcFBO, gradient, kBlitPatternWidth, kBlitPatternHeight, dstFBO,
                                   kBlitTargetWidth, kBlitTargetHeight, blit, GL_LINEAR, nullptr,
                                   "to a user framebuffer");
        ExpectBlitMatchesReference(srcFBO, gradient, kBlitPatternWidth, kBlitPatternHeight, 0,
                                   windowWidth, windowHeight, blit, GL_LINEAR, nullptr,
                                   "to the default framebuffer");
    }

    // From the default framebuffer, whose rows are stored flipped. The gradient repeats every 16
    // texels, so that it changes by 17 per texel, and a sample point off by a fraction of a texel
    // changes the result by more than the tolerance.
    const std::vector<GLColor> tile = MakeBlitGradient(16, 16);
    std::vector<GLColor> windowGradient(windowWidth * windowHeight);
    for (GLint y = 0; y < windowHeight; ++y)
    {
        for (GLint x = 0; x < windowWidth; ++x)
        {
            windowGradient[y * windowWidth + x] = tile[(y % 16) * 16 + x % 16];
        }
    }
    FillDefaultFramebuffer(windowGradient, windowWidth, windowHeight);
    const BlitCase kDefaultFramebufferCases[] = {
        // Magnify by 2, reading outside the first edges.
        {{-2, -3, 6, 5}, {2, 2, 18, 18}},
        // Magnify by 2, reading outside the far edges.
        {{windowWidth - 6, windowHeight - 5, windowWidth + 2, windowHeight + 3}, {2, 2, 18, 18}},
        // Magnify by 3 in x and 2 in y, flipped.
        {{100, 120, 108, 129}, {30, 1, 6, 19}},
        // Same size, flipped in x.
        {{100, 120, 112, 129}, {20, 3, 8, 12}},
    };
    for (const BlitCase &blit : kDefaultFramebufferCases)
    {
        ExpectBlitMatchesReference(0, windowGradient, windowWidth, windowHeight, dstFBO,
                                   kBlitTargetWidth, kBlitTargetHeight, blit, GL_LINEAR, nullptr,
                                   "from the default framebuffer");
    }
}

// Test blits that are clipped by the default framebuffer, whose rows are stored flipped: from it,
// with the source partly outside its edges, and to it, with the destination partly outside its far
// edges.
TEST_P(BlitFramebufferTest, ClippedBlitsWithDefaultFramebuffer)
{
    const GLsizei windowWidth  = getWindowWidth();
    const GLsizei windowHeight = getWindowHeight();

    const std::vector<GLColor> pattern = MakeBlitPattern(kBlitPatternWidth, kBlitPatternHeight);
    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kBlitPatternWidth,
                             kBlitPatternHeight, pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kBlitTargetWidth, kBlitTargetHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    constexpr BlitCorners kScissor = {6, 4, 25, 11};

    // To the default framebuffer, partly outside its far edges.
    const BlitCase kToDefaultFramebufferCases[] = {
        // Same size.
        {{0, 0, 12, 9}, {windowWidth - 5, windowHeight - 4, windowWidth + 7, windowHeight + 5}},
        // Magnify by 2.
        {{0, 0, 12, 9}, {windowWidth - 9, windowHeight - 7, windowWidth + 15, windowHeight + 11}},
        // Magnify by 2, flipped in both axes.
        {{0, 0, 12, 9}, {windowWidth + 15, windowHeight + 11, windowWidth - 9, windowHeight - 7}},
        // Minify by 2 in y, flipped in x, with the source partly outside too.
        {{-2, -4, 10, 8}, {windowWidth + 4, windowHeight - 3, windowWidth - 8, windowHeight + 3}},
    };
    const BlitCorners kWindowScissor = {windowWidth - 4, windowHeight - 6, windowWidth,
                                        windowHeight - 1};
    for (GLenum filter : {GL_NEAREST, GL_LINEAR})
    {
        for (const BlitCase &blit : kToDefaultFramebufferCases)
        {
            ExpectBlitMatchesReference(srcFBO, pattern, kBlitPatternWidth, kBlitPatternHeight, 0,
                                       windowWidth, windowHeight, blit, filter, nullptr,
                                       "to the default framebuffer");
            ExpectBlitMatchesReference(srcFBO, pattern, kBlitPatternWidth, kBlitPatternHeight, 0,
                                       windowWidth, windowHeight, blit, filter, &kWindowScissor,
                                       "to the default framebuffer");
        }
    }

    // From the default framebuffer, partly outside its edges.
    const std::vector<GLColor> windowPattern = MakeBlitPattern(windowWidth, windowHeight);
    FillDefaultFramebuffer(windowPattern, windowWidth, windowHeight);
    const BlitCase kFromDefaultFramebufferCases[] = {
        // Same size, outside the first edges.
        {{-3, -2, 9, 7}, {5, 4, 17, 13}},
        // Same size, outside the far edges.
        {{windowWidth - 6, windowHeight - 5, windowWidth + 3, windowHeight + 2}, {2, 3, 11, 10}},
        // Magnify by 2, outside the far edges.
        {{windowWidth - 6, windowHeight - 5, windowWidth + 6, windowHeight + 4}, {2, 3, 26, 21}},
        // Magnify by 2, flipped in y, outside the far edges.
        {{windowWidth - 6, windowHeight + 4, windowWidth + 6, windowHeight - 5}, {2, 3, 26, 21}},
        // Minify by 3, flipped in x, outside the first edges.
        {{10, -6, -26, 21}, {4, 2, 16, 11}},
    };
    for (GLenum filter : {GL_NEAREST, GL_LINEAR})
    {
        for (const BlitCase &blit : kFromDefaultFramebufferCases)
        {
            ExpectBlitMatchesReference(0, windowPattern, windowWidth, windowHeight, dstFBO,
                                       kBlitTargetWidth, kBlitTargetHeight, blit, filter, nullptr,
                                       "from the default framebuffer");
            ExpectBlitMatchesReference(0, windowPattern, windowWidth, windowHeight, dstFBO,
                                       kBlitTargetWidth, kBlitTargetHeight, blit, filter, &kScissor,
                                       "from the default framebuffer");
        }
    }
}

// Returns the contents of a color texture of width x textureHeight attached to a framebuffer with
// GL_FRAMEBUFFER_FLIP_Y_MESA that is framebufferHeight high. The rows of the window coordinates are
// in reverse order in the texture, from its last row, as glReadPixels() reads them. The texture
// rows that are in the framebuffer get the rows of windowPattern, and the others another color.
std::vector<GLColor> MakeMesaYFlippedTextureData(const std::vector<GLColor> &windowPattern,
                                                 GLsizei width,
                                                 GLsizei textureHeight,
                                                 GLsizei framebufferHeight)
{
    std::vector<GLColor> textureData(width * textureHeight, GLColor::magenta);
    for (GLint y = 0; y < framebufferHeight; ++y)
    {
        std::copy(windowPattern.begin() + y * width, windowPattern.begin() + (y + 1) * width,
                  textureData.begin() + (textureHeight - 1 - y) * width);
    }
    return textureData;
}

// Attaches to the framebuffer bound to GL_FRAMEBUFFER a color texture of width x textureHeight with
// the given contents and a depth renderbuffer of width x framebufferHeight, so that the framebuffer
// is framebufferHeight high (OpenGL ES 3.0 section 4.4.4.2), and sets GL_FRAMEBUFFER_FLIP_Y_MESA.
void InitMesaYFlippedFramebufferWithLargerColorTexture(GLuint texture,
                                                       GLuint depthRenderbuffer,
                                                       const std::vector<GLColor> &textureData,
                                                       GLsizei width,
                                                       GLsizei textureHeight,
                                                       GLsizei framebufferHeight)
{
    AttachBlitPatternTexture(texture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, width, textureHeight,
                             textureData.data());
    glBindRenderbuffer(GL_RENDERBUFFER, depthRenderbuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, width, framebufferHeight);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                              depthRenderbuffer);
    glFramebufferParameteriMESA(GL_FRAMEBUFFER, GL_FRAMEBUFFER_FLIP_Y_MESA, 1);
}

// Test blits between framebuffers with GL_FRAMEBUFFER_FLIP_Y_MESA whose color attachments are
// higher than the framebuffers, and between those and the default framebuffer. The blit rectangles
// are in window coordinates, and each attachment of a flipped framebuffer has their rows in
// reverse order from its last row, as glReadPixels() reads them.
TEST_P(BlitFramebufferTest, BlitsWithMesaYFlippedFramebuffersWithAttachmentsOfDifferentSizes)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_MESA_framebuffer_flip_y"));

    constexpr GLsizei kSrcTextureHeight = kBlitPatternHeight + 6;
    constexpr GLsizei kDstTextureHeight = kBlitTargetHeight + 6;

    const std::vector<GLColor> pattern = MakeBlitPattern(kBlitPatternWidth, kBlitPatternHeight);
    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    GLRenderbuffer srcDepth;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    InitMesaYFlippedFramebufferWithLargerColorTexture(
        srcTexture, srcDepth,
        MakeMesaYFlippedTextureData(pattern, kBlitPatternWidth, kSrcTextureHeight,
                                    kBlitPatternHeight),
        kBlitPatternWidth, kSrcTextureHeight, kBlitPatternHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    ASSERT_GL_NO_ERROR();
    ASSERT_EQ(pattern, ReadBlitPixels(kBlitPatternWidth, kBlitPatternHeight));

    const std::vector<GLColor> targetPattern = MakeBlitPattern(kBlitTargetWidth, kBlitTargetHeight);
    const std::vector<GLColor> dstTextureData = MakeMesaYFlippedTextureData(
        targetPattern, kBlitTargetWidth, kDstTextureHeight, kBlitTargetHeight);
    GLFramebuffer dstFBO;
    GLTexture dstTexture;
    GLRenderbuffer dstDepth;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
    InitMesaYFlippedFramebufferWithLargerColorTexture(dstTexture, dstDepth, dstTextureData,
                                                      kBlitTargetWidth, kDstTextureHeight,
                                                      kBlitTargetHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    ASSERT_GL_NO_ERROR();
    ASSERT_EQ(targetPattern, ReadBlitPixels(kBlitTargetWidth, kBlitTargetHeight));

    // Blits to dstFBO and compares the result with the CPU reference. A clear of dstFBO would
    // render to its attachments of different sizes, which not all backends support, so its texture
    // is uploaded again instead.
    auto expectBlitToDst = [&](GLuint srcFramebuffer, const std::vector<GLColor> &src,
                               GLsizei srcWidth, GLsizei srcHeight, const BlitCase &blit,
                               const BlitCorners *scissor, const char *label) {
        glBindTexture(GL_TEXTURE_2D, dstTexture);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kBlitTargetWidth, kDstTextureHeight, GL_RGBA,
                        GL_UNSIGNED_BYTE, dstTextureData.data());
        if (scissor)
        {
            glEnable(GL_SCISSOR_TEST);
            glScissor(scissor->x0, scissor->y0, scissor->x1 - scissor->x0,
                      scissor->y1 - scissor->y0);
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dstFBO);
        glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0,
                          blit.dst.y0, blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glDisable(GL_SCISSOR_TEST);
        ASSERT_GL_NO_ERROR();

        glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFBO);
        std::stringstream fullLabel;
        fullLabel << label << ": " << blit << (scissor ? " with scissor" : "");
        ExpectBlitPixelsEqual(
            ReferenceNearestBlit(src, srcWidth, srcHeight, targetPattern, kBlitTargetWidth,
                                 kBlitTargetHeight, blit, scissor),
            ReadBlitPixels(kBlitTargetWidth, kBlitTargetHeight), kBlitTargetWidth, fullLabel.str());
    };

    constexpr BlitCorners kScissor = {6, 4, 25, 11};
    std::vector<BlitCase> cases(std::begin(kScaledBlitCases), std::end(kScaledBlitCases));
    cases.insert(cases.end(), std::begin(kClippedBlitCases), std::end(kClippedBlitCases));
    // Same size, which can be a copy.
    cases.push_back({{0, 0, 12, 9}, {3, 2, 15, 11}});
    for (const BlitCase &blit : cases)
    {
        expectBlitToDst(srcFBO, pattern, kBlitPatternWidth, kBlitPatternHeight, blit, nullptr,
                        "between flipped framebuffers");
        expectBlitToDst(srcFBO, pattern, kBlitPatternWidth, kBlitPatternHeight, blit, &kScissor,
                        "between flipped framebuffers");
    }

    // To and from the default framebuffer, which is flipped and has its size.
    const GLsizei windowWidth  = getWindowWidth();
    const GLsizei windowHeight = getWindowHeight();
    for (const BlitCase &blit : cases)
    {
        ExpectBlitMatchesReference(srcFBO, pattern, kBlitPatternWidth, kBlitPatternHeight, 0,
                                   windowWidth, windowHeight, blit, GL_NEAREST, nullptr,
                                   "to the default framebuffer");
    }
    const std::vector<GLColor> windowPattern = MakeBlitPattern(windowWidth, windowHeight);
    FillDefaultFramebuffer(windowPattern, windowWidth, windowHeight);
    for (const BlitCase &blit : cases)
    {
        expectBlitToDst(0, windowPattern, windowWidth, windowHeight, blit, &kScissor,
                        "from the default framebuffer");
    }
}

// Test that blits whose rectangles have coordinates near the limits of GLint, which validation
// accepts as long as the extents fit in a GLint, write exactly the destination pixels whose
// GL_NEAREST source pixel is inside the read framebuffer, or nothing, with both filters.
TEST_P(BlitFramebufferTest, BlitsWithCoordinatesNearTheLimitsWriteTheRightPixels)
{
    constexpr GLint kMax               = std::numeric_limits<GLint>::max();
    const std::vector<GLColor> pattern = MakeBlitPattern(kBlitPatternWidth, kBlitPatternHeight);
    glClearColor(kBlitClearColor.R / 255.0f, kBlitClearColor.G / 255.0f, kBlitClearColor.B / 255.0f,
                 1.0f);

    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kBlitPatternWidth,
                             kBlitPatternHeight, pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kBlitTargetWidth, kBlitTargetHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    constexpr BlitCase kCases[] = {
        // Same size, with extents of kMax.
        {{-kMax + 47, 0, 47, 9}, {-kMax + 47, 0, 47, 9}},
        // As above, with both rectangles reversed.
        {{47, 0, -kMax + 47, 9}, {47, 0, -kMax + 47, 9}},
        // As above, with only the destination reversed, so that nothing is written.
        {{-kMax + 47, 0, 47, 9}, {47, 0, -kMax + 47, 9}},
        // Same size, flipped in x, from the largest coordinate.
        {{kMax, 0, 0, 9}, {-kMax + 27, 0, 27, 9}},
        // Magnify 2 pixels to kMax.
        {{0, 0, 2, 9}, {-1073741800, 0, 1073741847, 9}},
        // Magnify 2 pixels to kMax in both axes.
        {{0, 0, 2, 2}, {-1073741800, -1073741810, 1073741847, 1073741837}},
        // Minify kMax pixels to one.
        {{-1073741818, 0, 1073741829, 9}, {0, 0, 1, 9}},
        // As above, flipped.
        {{-1073741818, 0, 1073741829, 9}, {1, 0, 0, 9}},
        // Minify kMax pixels to 24 in y, so that nothing is written.
        {{0, -2147483000, 12, 647}, {0, 0, 32, 24}},
    };

    for (GLenum filter : {GL_NEAREST, GL_LINEAR})
    {
        for (bool toDefaultFramebuffer : {false, true})
        {
            const GLuint dstFramebuffer = toDefaultFramebuffer ? 0 : dstFBO.get();
            const GLsizei dstWidth  = toDefaultFramebuffer ? getWindowWidth() : kBlitTargetWidth;
            const GLsizei dstHeight = toDefaultFramebuffer ? getWindowHeight() : kBlitTargetHeight;
            const std::vector<GLColor> cleared(dstWidth * dstHeight, kBlitClearColor);
            for (const BlitCase &blit : kCases)
            {
                std::stringstream label;
                label << blit << (toDefaultFramebuffer ? " to the default framebuffer" : "")
                      << (filter == GL_LINEAR ? " with GL_LINEAR" : "");

                glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
                glClear(GL_COLOR_BUFFER_BIT);
                glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
                glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0,
                                  blit.dst.y0, blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT,
                                  filter);
                ASSERT_GL_NO_ERROR();
                glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFramebuffer);
                const std::vector<GLColor> expected =
                    ReferenceNearestBlit(pattern, kBlitPatternWidth, kBlitPatternHeight, cleared,
                                         dstWidth, dstHeight, blit, nullptr);
                const std::vector<GLColor> actual = ReadBlitPixels(dstWidth, dstHeight);
                size_t mismatches                 = 0;
                for (size_t i = 0; i < expected.size(); ++i)
                {
                    if ((expected[i] == kBlitClearColor) != (actual[i] == kBlitClearColor) &&
                        mismatches++ < 4)
                    {
                        ADD_FAILURE()
                            << label.str() << ": pixel (" << i % dstWidth << ", " << i / dstWidth
                            << ") is " << actual[i] << ", expected " << expected[i];
                    }
                }
                EXPECT_EQ(0u, mismatches) << label.str();
            }
        }
    }
}

// Test GL_NEAREST blits whose destination rectangle is much larger than the draw framebuffer,
// which magnify a few texels so much that the source texel changes only once inside the draw
// framebuffer. GL_NEAREST must take the texel exactly.
TEST_P(BlitFramebufferTest, NearestBlitsWithLargeCallExtents)
{
    GLint maxTextureSize      = 0;
    GLint maxRenderbufferSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &maxRenderbufferSize);
    const GLsizei dstWidth       = std::min({16384, maxTextureSize, maxRenderbufferSize});
    constexpr GLsizei kDstHeight = 4;
    constexpr GLsizei kSrcSize   = 16;

    const std::vector<GLColor> pattern = MakeBlitPattern(kSrcSize, kSrcSize);
    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kSrcSize, kSrcSize,
                             pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, dstWidth, kDstHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // A destination 65537 pixels wide, in which 2 source texels change at the middle of the draw
    // framebuffer.
    const GLint x0          = dstWidth / 2 - 32768;
    const GLint x1          = x0 + 65537;
    const BlitCase kCases[] = {
        {{0, 0, 2, 2}, {x0, 0, x1, kDstHeight}},
        // Flipped in x.
        {{0, 0, 2, 2}, {x1, 0, x0, kDstHeight}},
        // Also in y, where the sample point of row 2 is the edge between the texels.
        {{0, 0, 2, 2}, {x0, -32766, x1, 32771}},
        // From an offset, flipped in y.
        {{5, 3, 7, 5}, {x0, 32771, x1, -32766}},
        // Nearly the same size, which needs more than 32 bits for the exact mapping.
        {{-1073741823, 0, 1073741823, 4}, {-1073741820, 0, 1073741827, kDstHeight}},
    };

    for (const BlitCase &blit : kCases)
    {
        ExpectBlitMatchesReference(srcFBO, pattern, kSrcSize, kSrcSize, dstFBO, dstWidth,
                                   kDstHeight, blit, GL_NEAREST, nullptr, "large extents");
    }
}

// Test blits whose rectangles have coordinates near the limits of GLint, which validation accepts
// as long as the extents fit in a GLint. They must write exactly what GL_NEAREST defines, or
// nothing where no source pixel is inside the read framebuffer, and GL_LINEAR must write the same
// pixels.
TEST_P(BlitFramebufferTest, BlitsWithCoordinatesNearTheLimits)
{
    constexpr GLint kMax               = std::numeric_limits<GLint>::max();
    const std::vector<GLColor> pattern = MakeBlitPattern(kBlitPatternWidth, kBlitPatternHeight);
    glClearColor(kBlitClearColor.R / 255.0f, kBlitClearColor.G / 255.0f, kBlitClearColor.B / 255.0f,
                 1.0f);

    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kBlitPatternWidth,
                             kBlitPatternHeight, pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kBlitTargetWidth, kBlitTargetHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    constexpr BlitCase kCases[] = {
        // Same size, with extents of kMax.
        {{-kMax + 47, 0, 47, 9}, {-kMax + 47, 0, 47, 9}},
        // As above, with both rectangles reversed.
        {{47, 0, -kMax + 47, 9}, {47, 0, -kMax + 47, 9}},
        // As above, with only the destination reversed, so that nothing is written.
        {{-kMax + 47, 0, 47, 9}, {47, 0, -kMax + 47, 9}},
        // Same size, flipped in x, from the largest coordinate.
        {{kMax, 0, 0, 9}, {-kMax + 27, 0, 27, 9}},
        // Magnify 2 pixels to kMax.
        {{0, 0, 2, 9}, {-1073741800, 0, 1073741847, 9}},
        // Magnify 2 pixels to kMax in both axes.
        {{0, 0, 2, 2}, {-1073741800, -1073741810, 1073741847, 1073741837}},
        // Minify kMax pixels to one.
        {{-1073741818, 0, 1073741829, 9}, {0, 0, 1, 9}},
        // As above, flipped.
        {{-1073741818, 0, 1073741829, 9}, {1, 0, 0, 9}},
        // Minify kMax pixels to 24 in y, so that nothing is written.
        {{0, -2147483000, 12, 647}, {0, 0, 32, 24}},
    };

    for (GLenum filter : {GL_NEAREST, GL_LINEAR})
    {
        for (bool toDefaultFramebuffer : {false, true})
        {
            const GLuint dstFramebuffer = toDefaultFramebuffer ? 0 : dstFBO.get();
            const GLsizei dstWidth  = toDefaultFramebuffer ? getWindowWidth() : kBlitTargetWidth;
            const GLsizei dstHeight = toDefaultFramebuffer ? getWindowHeight() : kBlitTargetHeight;
            const std::vector<GLColor> cleared(dstWidth * dstHeight, kBlitClearColor);
            for (const BlitCase &blit : kCases)
            {
                std::stringstream label;
                label << blit << (toDefaultFramebuffer ? " to the default framebuffer" : "")
                      << (filter == GL_LINEAR ? " with GL_LINEAR" : "");
                if (filter == GL_NEAREST)
                {
                    ExpectBlitMatchesReference(srcFBO, pattern, kBlitPatternWidth,
                                               kBlitPatternHeight, dstFramebuffer, dstWidth,
                                               dstHeight, blit, filter, nullptr, "near the limits");
                    continue;
                }

                // With GL_LINEAR, check only which pixels are written.
                glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
                glClear(GL_COLOR_BUFFER_BIT);
                glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
                glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0,
                                  blit.dst.y0, blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT,
                                  GL_LINEAR);
                ASSERT_GL_NO_ERROR();
                glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFramebuffer);
                const std::vector<GLColor> expected =
                    ReferenceNearestBlit(pattern, kBlitPatternWidth, kBlitPatternHeight, cleared,
                                         dstWidth, dstHeight, blit, nullptr);
                const std::vector<GLColor> actual = ReadBlitPixels(dstWidth, dstHeight);
                size_t mismatches                 = 0;
                for (size_t i = 0; i < expected.size(); ++i)
                {
                    if ((expected[i] == kBlitClearColor) != (actual[i] == kBlitClearColor) &&
                        mismatches++ < 4)
                    {
                        ADD_FAILURE()
                            << label.str() << ": pixel (" << i % dstWidth << ", " << i / dstWidth
                            << ") is " << actual[i] << ", expected " << expected[i];
                    }
                }
                EXPECT_EQ(0u, mismatches) << label.str();
            }
        }
    }
}

// A pattern for GL_LINEAR blits that scale in one axis only. Red is smooth in the scaled axis,
// where the filter interpolates it, and green and blue change by large steps between the texels of
// the unscaled axis, where no filtering is applied (OpenGL ES 3.0 specification, section 4.3.3), so
// that sampling there anywhere but at the texel centers changes them.
std::vector<GLColor> MakeBlitOneUnscaledAxisPattern(GLsizei width, GLsizei height, bool unscaledX)
{
    const GLsizei scaledSize = unscaledX ? height : width;
    std::vector<GLColor> pattern(width * height);
    for (GLint y = 0; y < height; ++y)
    {
        for (GLint x = 0; x < width; ++x)
        {
            const GLint unscaled   = unscaledX ? x : y;
            const GLint scaled     = unscaledX ? y : x;
            const GLubyte contrast = static_cast<GLubyte>((unscaled * 151 + 23) % 256);
            pattern[y * width + x] = MakeGLColor(scaled * 255 / std::max(scaledSize - 1, 1),
                                                 contrast, 255 - contrast, 255);
        }
    }
    return pattern;
}

// Clears dstFramebuffer to kBlitClearColor, does a GL_LINEAR blit to it from srcFramebuffer, whose
// read buffer holds src, that scales in one axis only, and compares the result with the CPU
// reference: red, which the pattern of MakeBlitOneUnscaledAxisPattern() changes in the scaled axis
// only, within one, and the other channels exactly.
void ExpectLinearBlitWithOneUnscaledAxisMatchesReference(GLuint srcFramebuffer,
                                                         const std::vector<GLColor> &src,
                                                         GLsizei srcWidth,
                                                         GLsizei srcHeight,
                                                         GLuint dstFramebuffer,
                                                         GLsizei dstWidth,
                                                         GLsizei dstHeight,
                                                         const BlitCase &blit,
                                                         const std::string &label)
{
    glBindFramebuffer(GL_FRAMEBUFFER, dstFramebuffer);
    glClearColor(kBlitClearColor.R / 255.0f, kBlitClearColor.G / 255.0f, kBlitClearColor.B / 255.0f,
                 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFramebuffer);
    glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0, blit.dst.y0,
                      blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFramebuffer);
    const std::vector<GLColor> actual   = ReadBlitPixels(dstWidth, dstHeight);
    const std::vector<GLColor> expected = ReferenceLinearBlit(
        src, srcWidth, srcHeight, std::vector<GLColor>(dstWidth * dstHeight, kBlitClearColor),
        dstWidth, dstHeight, blit);
    size_t mismatches = 0;
    for (size_t i = 0; i < expected.size(); ++i)
    {
        const bool near = std::abs(int(expected[i].R) - int(actual[i].R)) <= 1 &&
                          expected[i].G == actual[i].G && expected[i].B == actual[i].B &&
                          expected[i].A == actual[i].A;
        if (!near)
        {
            if (mismatches < 4)
            {
                ADD_FAILURE() << label << ": " << blit << ": pixel (" << i % dstWidth << ", "
                              << i / dstWidth << ") is " << actual[i] << ", expected "
                              << expected[i] << " with red within 1";
            }
            ++mismatches;
        }
    }
    EXPECT_EQ(0u, mismatches) << label << ": " << blit;
}

// Test GL_LINEAR blits that scale in one axis and not in the other, where they must not filter
// (OpenGL ES 3.0 specification, section 4.3.3): the unscaled axis is offset or flipped, and the
// scaled one magnified or minified, from and to the default framebuffer, whose rows are stored
// flipped.
TEST_P(BlitFramebufferTest, LinearBlitsWithOneUnscaledAxis)
{
    constexpr GLsizei kSrcSize = 16;

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kBlitTargetWidth, kBlitTargetHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    const GLsizei windowWidth  = getWindowWidth();
    const GLsizei windowHeight = getWindowHeight();

    // The cases unscaled in x. Those unscaled in y are the same, transposed.
    constexpr BlitCase kCases[] = {
        // Offset in x, magnified by 3 in y.
        {{2, 1, 10, 7}, {5, 3, 13, 21}},
        // The source flipped in x.
        {{10, 1, 2, 7}, {5, 3, 13, 21}},
        // The destination flipped in x, with the source partly outside the read framebuffer,
        // magnified by 2 in y.
        {{-3, 0, 9, 9}, {20, 2, 8, 20}},
        // Flipped in x, minified from 16 to 7 in y.
        {{4, 0, 12, 16}, {30, 3, 22, 10}},
    };
    const BlitCase kDefaultFramebufferCases[] = {
        // Offset in x, magnified by 2 in y.
        {{200, 100, 216, 109}, {3, 2, 19, 20}},
        // Flipped in x.
        {{216, 100, 200, 109}, {3, 2, 19, 20}},
        // Flipped in x and in y, minified by 3 in y, partly outside the far edges.
        {{windowWidth + 3, windowHeight, windowWidth - 13, windowHeight - 21}, {4, 1, 20, 8}},
    };
    auto transpose = [](const BlitCase &blit) {
        return BlitCase{{blit.src.y0, blit.src.x0, blit.src.y1, blit.src.x1},
                        {blit.dst.y0, blit.dst.x0, blit.dst.y1, blit.dst.x1}};
    };

    for (bool unscaledX : {true, false})
    {
        const char *axis = unscaledX ? "unscaled in x" : "unscaled in y";
        const std::vector<GLColor> pattern =
            MakeBlitOneUnscaledAxisPattern(kSrcSize, kSrcSize, unscaledX);
        GLFramebuffer srcFBO;
        GLTexture srcTexture;
        glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
        AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kSrcSize,
                                 kSrcSize, pattern.data());
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        for (const BlitCase &caseX : kCases)
        {
            const BlitCase blit = unscaledX ? caseX : transpose(caseX);
            ExpectLinearBlitWithOneUnscaledAxisMatchesReference(
                srcFBO, pattern, kSrcSize, kSrcSize, dstFBO, kBlitTargetWidth, kBlitTargetHeight,
                blit, std::string("to a user framebuffer, ") + axis);
            ExpectLinearBlitWithOneUnscaledAxisMatchesReference(
                srcFBO, pattern, kSrcSize, kSrcSize, 0, windowWidth, windowHeight, blit,
                std::string("to the default framebuffer, ") + axis);
        }

        const std::vector<GLColor> windowPattern =
            MakeBlitOneUnscaledAxisPattern(windowWidth, windowHeight, unscaledX);
        FillDefaultFramebuffer(windowPattern, windowWidth, windowHeight);
        for (const BlitCase &caseX : kDefaultFramebufferCases)
        {
            const BlitCase blit = unscaledX ? caseX : transpose(caseX);
            ExpectLinearBlitWithOneUnscaledAxisMatchesReference(
                0, windowPattern, windowWidth, windowHeight, dstFBO, kBlitTargetWidth,
                kBlitTargetHeight, blit, std::string("from the default framebuffer, ") + axis);
        }
    }
}

// A pattern that changes by large steps between all neighboring texels, so that a GL_LINEAR blit
// that samples anywhere but at the texel centers changes it.
std::vector<GLColor> MakeBlitHighContrastPattern(GLsizei width, GLsizei height)
{
    std::vector<GLColor> pattern(width * height);
    for (GLint y = 0; y < height; ++y)
    {
        for (GLint x = 0; x < width; ++x)
        {
            pattern[y * width + x] = MakeGLColor((x * 151 + 23) % 256, (y * 97 + 41) % 256,
                                                 ((x + y) * 53 + 7) % 256, 255);
        }
    }
    return pattern;
}

// Test GL_LINEAR blits that don't scale, which must not filter (OpenGL ES 3.0 specification,
// section 4.3.3), flipped and offset, from and to the default framebuffer.
TEST_P(BlitFramebufferTest, UnscaledLinearBlits)
{
    constexpr GLsizei kSrcSize         = 16;
    const std::vector<GLColor> pattern = MakeBlitHighContrastPattern(kSrcSize, kSrcSize);

    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kSrcSize, kSrcSize,
                             pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kBlitTargetWidth, kBlitTargetHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    const GLsizei windowWidth  = getWindowWidth();
    const GLsizei windowHeight = getWindowHeight();

    constexpr BlitCase kCases[] = {
        // The destination flipped in both axes.
        {{0, 0, 16, 16}, {16, 16, 0, 0}},
        // The source flipped in x, offset.
        {{16, 0, 0, 16}, {3, 5, 19, 21}},
        // The source flipped in y and the destination in x.
        {{0, 16, 16, 0}, {20, 1, 4, 17}},
        // Partly outside the read framebuffer.
        {{-5, -7, 11, 9}, {9, 4, 25, 20}},
        // Partly outside both framebuffers, flipped in y.
        {{6, -3, 22, 13}, {20, 30, 36, 14}},
    };
    for (const BlitCase &blit : kCases)
    {
        ExpectBlitMatchesReference(srcFBO, pattern, kSrcSize, kSrcSize, dstFBO, kBlitTargetWidth,
                                   kBlitTargetHeight, blit, GL_LINEAR, nullptr,
                                   "to a user framebuffer");
        ExpectBlitMatchesReference(srcFBO, pattern, kSrcSize, kSrcSize, 0, windowWidth,
                                   windowHeight, blit, GL_LINEAR, nullptr,
                                   "to the default framebuffer");
    }

    const std::vector<GLColor> windowPattern =
        MakeBlitHighContrastPattern(windowWidth, windowHeight);
    FillDefaultFramebuffer(windowPattern, windowWidth, windowHeight);
    const BlitCase kDefaultFramebufferCases[] = {
        // Offset.
        {{200, 100, 216, 120}, {3, 2, 19, 22}},
        // Flipped in both axes.
        {{216, 120, 200, 100}, {3, 2, 19, 22}},
        // Flipped in y, partly outside the far edges.
        {{windowWidth - 9, windowHeight + 4, windowWidth + 7, windowHeight - 16}, {2, 1, 18, 21}},
    };
    for (const BlitCase &blit : kDefaultFramebufferCases)
    {
        ExpectBlitMatchesReference(0, windowPattern, windowWidth, windowHeight, dstFBO,
                                   kBlitTargetWidth, kBlitTargetHeight, blit, GL_LINEAR, nullptr,
                                   "from the default framebuffer");
    }
}

// Test GL_LINEAR blits that don't scale, with call rectangles far from the origin, mostly outside
// the framebuffers, flipped and not.
TEST_P(BlitFramebufferTest, UnscaledLinearBlitsWithLargeCallRectangles)
{
    constexpr GLsizei kSrcSize         = 16;
    const std::vector<GLColor> pattern = MakeBlitHighContrastPattern(kSrcSize, kSrcSize);

    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kSrcSize, kSrcSize,
                             pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kBlitTargetWidth, kBlitTargetHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    constexpr GLint kLarge      = 1 << 20;
    constexpr GLint kLimit      = 1073741823;
    constexpr BlitCase kCases[] = {
        // Destination pixel (x, y) reads source pixel (x + 3, y + 2).
        {{-kLarge + 3, -kLarge + 2, kLarge + 3, kLarge + 2}, {-kLarge, -kLarge, kLarge, kLarge}},
        // Flipped in x, so that destination column x reads source column 15 - x, and offset in y.
        {{kLarge + 16, -kLarge - 5, -kLarge + 16, kLarge - 5}, {-kLarge, -kLarge, kLarge, kLarge}},
        // Extents of 2^31 - 1, flipped in y, so that destination row y reads source row 12 - y.
        {{-kLimit + 5, kLimit + 13, kLimit + 6, -kLimit + 12},
         {-kLimit, -kLimit, kLimit + 1, kLimit + 1}},
    };
    for (const BlitCase &blit : kCases)
    {
        ExpectBlitMatchesReference(srcFBO, pattern, kSrcSize, kSrcSize, dstFBO, kBlitTargetWidth,
                                   kBlitTargetHeight, blit, GL_LINEAR, nullptr, "large rectangles");
    }
}

// Test that blits to formats without alpha write an alpha of one, whether or not they scale.
TEST_P(BlitFramebufferTest, BlitToFormatsWithoutAlpha)
{
    constexpr GLsizei kSize = 8;
    std::vector<GLColor> pattern(kSize * kSize);
    for (GLint i = 0; i < kSize * kSize; ++i)
    {
        pattern[i] = MakeGLColor(i % kSize * 32, i / kSize * 32, 0x80, 0x80);
    }

    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kSize, kSize,
                             pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    for (GLenum dstFormat : {GL_RGB8, GL_RGB565})
    {
        for (GLsizei dstSize : {kSize, 2 * kSize})
        {
            GLFramebuffer dstFBO;
            GLRenderbuffer dstRBO;
            initColorFBO(&dstFBO, &dstRBO, dstFormat, dstSize, dstSize);
            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
            glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
            glClear(GL_COLOR_BUFFER_BIT);

            glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
            glBlitFramebuffer(0, 0, kSize, kSize, 0, 0, dstSize, dstSize, GL_COLOR_BUFFER_BIT,
                              GL_NEAREST);
            ASSERT_GL_NO_ERROR();

            glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFBO);
            const std::vector<GLColor> actual = ReadBlitPixels(dstSize, dstSize);
            const GLint scale                 = dstSize / kSize;
            for (GLint y = 0; y < dstSize; ++y)
            {
                for (GLint x = 0; x < dstSize; ++x)
                {
                    GLColor expected = pattern[y / scale * kSize + x / scale];
                    expected.A       = 255;
                    EXPECT_NEAR(expected.R, actual[y * dstSize + x].R, 8);
                    EXPECT_NEAR(expected.G, actual[y * dstSize + x].G, 8);
                    EXPECT_NEAR(expected.B, actual[y * dstSize + x].B, 8);
                    EXPECT_EQ(expected.A, actual[y * dstSize + x].A)
                        << "format " << dstFormat << " size " << dstSize << " pixel (" << x << ", "
                        << y << ")";
                }
            }
        }
    }
}

// Test that blits from a format without alpha read an alpha of one, whether or not they scale.
TEST_P(BlitFramebufferTest, BlitFromFormatWithoutAlpha)
{
    constexpr GLsizei kSize = 8;

    GLFramebuffer srcFBO;
    GLRenderbuffer srcRBO;
    initColorFBO(&srcFBO, &srcRBO, GL_RGB8, kSize, kSize);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // Draw with an alpha that the framebuffer does not store.
    ANGLE_GL_PROGRAM(drawColor, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    glUseProgram(drawColor);
    GLint colorLoc = glGetUniformLocation(drawColor, essl1_shaders::ColorUniform());
    ASSERT_NE(-1, colorLoc);
    glUniform4f(colorLoc, 0.0f, 1.0f, 0.0f, 0.5f);
    glViewport(0, 0, kSize, kSize);
    drawQuad(drawColor, essl1_shaders::PositionAttrib(), 0.5f);
    ASSERT_GL_NO_ERROR();

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, 3 * kSize, 3 * kSize);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
    // Same size.
    glBlitFramebuffer(0, 0, kSize, kSize, 0, 0, kSize, kSize, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    // Scaled.
    glBlitFramebuffer(0, 0, kSize, kSize, kSize, kSize, 3 * kSize, 3 * kSize, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFBO);
    EXPECT_PIXEL_RECT_EQ(0, 0, kSize, kSize, GLColor::green);
    EXPECT_PIXEL_RECT_EQ(kSize, kSize, 2 * kSize, 2 * kSize, GLColor::green);
}

// Test that a same-size blit between formats without alpha stores an alpha of one, also when the
// source's storage has another alpha. Sampling the destination shows its stored alpha.
TEST_P(BlitFramebufferTest, SameSizeBlitBetweenFormatsWithoutAlpha)
{
    constexpr GLsizei kSize = 8;

    GLFramebuffer srcFBO;
    GLRenderbuffer srcRBO;
    initColorFBO(&srcFBO, &srcRBO, GL_RGB8, kSize, kSize);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // Draw with an alpha that the framebuffer does not store.
    ANGLE_GL_PROGRAM(drawColor, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    glUseProgram(drawColor);
    GLint colorLoc = glGetUniformLocation(drawColor, essl1_shaders::ColorUniform());
    ASSERT_NE(-1, colorLoc);
    glUniform4f(colorLoc, 0.0f, 1.0f, 0.0f, 0.5f);
    glViewport(0, 0, kSize, kSize);
    drawQuad(drawColor, essl1_shaders::PositionAttrib(), 0.5f);
    ASSERT_GL_NO_ERROR();

    GLFramebuffer dstFBO;
    GLTexture dstTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
    glBindTexture(GL_TEXTURE_2D, dstTexture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGB8, kSize, kSize);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstTexture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
    glBlitFramebuffer(0, 0, kSize, kSize, 0, 0, kSize, kSize, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    // Sample the destination into a framebuffer with alpha.
    GLFramebuffer sampledFBO;
    GLRenderbuffer sampledRBO;
    initColorFBO(&sampledFBO, &sampledRBO, GL_RGBA8, kSize, kSize);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    ANGLE_GL_PROGRAM(drawTexture, essl1_shaders::vs::Texture2D(), essl1_shaders::fs::Texture2D());
    glBindTexture(GL_TEXTURE_2D, dstTexture);
    drawQuad(drawTexture, essl1_shaders::PositionAttrib(), 0.5f);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_RECT_EQ(0, 0, kSize, kSize, GLColor::green);
}

// Packs integer pixels with the given number of channels and type for glTexSubImage2D.
std::vector<uint8_t> PackBlitIntegerPixels(const std::vector<GLColor32I> &pixels,
                                           GLuint channels,
                                           GLenum type)
{
    std::vector<uint8_t> data;
    for (const GLColor32I &pixel : pixels)
    {
        const GLint values[4] = {pixel.R, pixel.G, pixel.B, pixel.A};
        for (GLuint c = 0; c < channels; ++c)
        {
            uint8_t bytes[4] = {};
            size_t size      = 0;
            switch (type)
            {
                case GL_UNSIGNED_BYTE:
                    bytes[0] = static_cast<uint8_t>(values[c]);
                    size     = 1;
                    break;
                case GL_SHORT:
                {
                    const GLshort value = static_cast<GLshort>(values[c]);
                    memcpy(bytes, &value, sizeof(value));
                    size = sizeof(value);
                    break;
                }
                default:
                    memcpy(bytes, &values[c], sizeof(GLint));
                    size = sizeof(GLint);
                    break;
            }
            data.insert(data.end(), bytes, bytes + size);
        }
    }
    return data;
}

// Returns what reading a pixel of a format with the given number of channels gives: missing color
// channels read as 0 and missing alpha as 1.
GLColor32I ReadAsBlitChannels(const GLColor32I &pixel, GLuint channels)
{
    return GLColor32I(pixel.R, channels > 1 ? pixel.G : 0, channels > 2 ? pixel.B : 0,
                      channels > 3 ? pixel.A : 1);
}

// Test scaled, flipped and clipped blits between integer formats where the source or the
// destination has no alpha, which reads as one.
TEST_P(BlitFramebufferTest, ScaledBlitsBetweenIntegerFormatsWithoutAlpha)
{
    struct IntegerFormat
    {
        GLenum internalFormat;
        GLenum format;
        GLenum type;
        GLuint channels;
    };
    struct FormatPair
    {
        IntegerFormat src;
        IntegerFormat dst;
        bool isSigned;
    };
    constexpr FormatPair kPairs[] = {
        {{GL_RGBA8UI, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, 4},
         {GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE, 1},
         false},
        {{GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE, 1},
         {GL_RGBA32UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT, 4},
         false},
        {{GL_RGBA16I, GL_RGBA_INTEGER, GL_SHORT, 4}, {GL_RG16I, GL_RG_INTEGER, GL_SHORT, 2}, true},
    };

    std::vector<BlitCase> cases(std::begin(kScaledBlitCases), std::end(kScaledBlitCases));
    cases.insert(cases.end(), std::begin(kClippedBlitCases), std::end(kClippedBlitCases));

    for (const FormatPair &pair : kPairs)
    {
        std::vector<GLColor32I> pattern(kBlitPatternWidth * kBlitPatternHeight);
        for (GLint y = 0; y < kBlitPatternHeight; ++y)
        {
            for (GLint x = 0; x < kBlitPatternWidth; ++x)
            {
                const GLColor color = MakeBlitPatternColor(x, y);
                pattern[y * kBlitPatternWidth + x] =
                    pair.isSigned ? GLColor32I(-color.R, color.G - 128, color.B, -1000 - x - y)
                                  : GLColor32I(color.R, color.G, color.B, color.A);
            }
        }
        const std::vector<GLColor32I> initial(kBlitTargetWidth * kBlitTargetHeight,
                                              GLColor32I(7, 8, 9, 10));

        GLFramebuffer srcFBO;
        GLTexture srcTexture;
        glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
        const std::vector<uint8_t> srcData =
            PackBlitIntegerPixels(pattern, pair.src.channels, pair.src.type);
        AttachBlitPatternTexture(srcTexture, pair.src.internalFormat, pair.src.format,
                                 pair.src.type, kBlitPatternWidth, kBlitPatternHeight,
                                 srcData.data());
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        GLFramebuffer dstFBO;
        GLTexture dstTexture;
        glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
        glBindTexture(GL_TEXTURE_2D, dstTexture);
        glTexStorage2D(GL_TEXTURE_2D, 1, pair.dst.internalFormat, kBlitTargetWidth,
                       kBlitTargetHeight);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstTexture, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        const std::vector<uint8_t> initialData =
            PackBlitIntegerPixels(initial, pair.dst.channels, pair.dst.type);

        // What the source and the initial destination read as through the destination format.
        std::vector<GLColor32I> expectedSource(pattern.size());
        for (size_t i = 0; i < pattern.size(); ++i)
        {
            expectedSource[i] = ReadAsBlitChannels(
                ReadAsBlitChannels(pattern[i], pair.src.channels), pair.dst.channels);
        }
        std::vector<GLColor32I> expectedInitial(initial.size());
        for (size_t i = 0; i < initial.size(); ++i)
        {
            expectedInitial[i] = ReadAsBlitChannels(initial[i], pair.dst.channels);
        }

        for (const BlitCase &blit : cases)
        {
            glBindTexture(GL_TEXTURE_2D, dstTexture);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kBlitTargetWidth, kBlitTargetHeight,
                            pair.dst.format, pair.dst.type, initialData.data());
            glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
            glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0,
                              blit.dst.y0, blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT,
                              GL_NEAREST);
            ASSERT_GL_NO_ERROR();

            glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFBO);
            std::vector<GLColor32I> actual(kBlitTargetWidth * kBlitTargetHeight);
            glReadPixels(0, 0, kBlitTargetWidth, kBlitTargetHeight, GL_RGBA_INTEGER,
                         pair.isSigned ? GL_INT : GL_UNSIGNED_INT, actual.data());
            ASSERT_GL_NO_ERROR();
            std::stringstream label;
            label << blit << " from format " << pair.src.internalFormat << " to format "
                  << pair.dst.internalFormat;
            ExpectBlitPixelsEqual(
                ReferenceNearestBlit(expectedSource, kBlitPatternWidth, kBlitPatternHeight,
                                     expectedInitial, kBlitTargetWidth, kBlitTargetHeight, blit,
                                     nullptr),
                actual, kBlitTargetWidth, label.str());
        }
    }
}

// Test scaled, flipped, clipped and same-size blits between normalized formats, to several draw
// buffers at once.
TEST_P(BlitFramebufferTest, ScaledBlitsToDrawBuffersOfDifferentFormats)
{
    // Channel values that all the formats below store exactly.
    constexpr GLubyte kValues[] = {0x00, 0x55, 0xAA, 0xFF};
    std::vector<GLColor> pattern(kBlitPatternWidth * kBlitPatternHeight);
    for (GLint y = 0; y < kBlitPatternHeight; ++y)
    {
        for (GLint x = 0; x < kBlitPatternWidth; ++x)
        {
            pattern[y * kBlitPatternWidth + x] = GLColor(
                kValues[x % 4], kValues[y % 4], kValues[(x + y) % 4], kValues[(x / 4 + y) % 4]);
        }
    }

    GLFramebuffer srcFBO;
    GLTexture srcTexture;
    glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
    AttachBlitPatternTexture(srcTexture, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, kBlitPatternWidth,
                             kBlitPatternHeight, pattern.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    struct DrawBufferFormat
    {
        GLenum format;
        // Which channels the format stores; the others read as 0, and alpha as 255.
        bool hasGreen;
        bool hasBlue;
        bool hasAlpha;
    };
    constexpr DrawBufferFormat kFormats[] = {
        {GL_RGB10_A2, true, true, true},
        {GL_RGB8, true, true, false},
        {GL_RG8, true, false, false},
        {GL_R8, false, false, false},
    };
    constexpr GLsizei kFormatCount = static_cast<GLsizei>(ArraySize(kFormats));

    GLint maxDrawBuffers = 0;
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &maxDrawBuffers);
    ANGLE_SKIP_TEST_IF(maxDrawBuffers < kFormatCount);

    GLFramebuffer dstFBO;
    glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
    std::array<GLRenderbuffer, kFormatCount> dstRBOs;
    std::array<GLenum, kFormatCount> drawBuffers;
    for (GLsizei i = 0; i < kFormatCount; ++i)
    {
        glBindRenderbuffer(GL_RENDERBUFFER, dstRBOs[i]);
        glRenderbufferStorage(GL_RENDERBUFFER, kFormats[i].format, kBlitTargetWidth,
                              kBlitTargetHeight);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_RENDERBUFFER,
                                  dstRBOs[i]);
        drawBuffers[i] = GL_COLOR_ATTACHMENT0 + i;
    }
    glDrawBuffers(kFormatCount, drawBuffers.data());
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    std::vector<BlitCase> cases(std::begin(kScaledBlitCases), std::end(kScaledBlitCases));
    cases.insert(cases.end(), std::begin(kClippedBlitCases), std::end(kClippedBlitCases));
    // Same size.
    cases.push_back({{0, 0, kBlitPatternWidth, kBlitPatternHeight},
                     {3, 2, 3 + kBlitPatternWidth, 2 + kBlitPatternHeight}});
    for (const BlitCase &blit : cases)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
        glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0,
                          blit.dst.y0, blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        ASSERT_GL_NO_ERROR();

        glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFBO);
        for (GLsizei i = 0; i < kFormatCount; ++i)
        {
            const DrawBufferFormat &format = kFormats[i];
            std::vector<GLColor> formatPattern(pattern);
            for (GLColor &color : formatPattern)
            {
                color.G = format.hasGreen ? color.G : 0;
                color.B = format.hasBlue ? color.B : 0;
                color.A = format.hasAlpha ? color.A : 255;
            }
            const std::vector<GLColor> cleared(kBlitTargetWidth * kBlitTargetHeight,
                                               GLColor(0, 0, 0, format.hasAlpha ? 0 : 255));

            glReadBuffer(GL_COLOR_ATTACHMENT0 + i);
            std::stringstream label;
            label << blit << " to draw buffer " << i << " of format " << format.format;
            ExpectBlitPixelsEqual(
                ReferenceNearestBlit(formatPattern, kBlitPatternWidth, kBlitPatternHeight, cleared,
                                     kBlitTargetWidth, kBlitTargetHeight, blit, nullptr),
                ReadBlitPixels(kBlitTargetWidth, kBlitTargetHeight), kBlitTargetWidth, label.str());
        }
    }
}

// Test scaled and flipped blits from float formats, including 32-bit ones, which WebGPU can't
// filter without an optional feature.
TEST_P(BlitFramebufferTest, ScaledBlitsFromFloatFormats)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_color_buffer_float"));

    const std::vector<GLColor> pattern = MakeBlitPattern(kBlitPatternWidth, kBlitPatternHeight);
    std::vector<GLfloat> patternData;
    std::vector<GLushort> halfPatternData;
    std::vector<GLfloat> redPatternData;
    for (const GLColor &color : pattern)
    {
        for (size_t c = 0; c < 4; ++c)
        {
            patternData.push_back(color[c] / 255.0f);
            halfPatternData.push_back(gl::float32ToFloat16(color[c] / 255.0f));
        }
        redPatternData.push_back(color.R / 255.0f);
    }

    GLFramebuffer dstFBO;
    GLRenderbuffer dstRBO;
    initColorFBO(&dstFBO, &dstRBO, GL_RGBA8, kBlitTargetWidth, kBlitTargetHeight);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    const GLColor clearColor(0x11, 0x22, 0x33, 0xFF);
    const std::vector<GLColor> cleared(kBlitTargetWidth * kBlitTargetHeight, clearColor);

    for (GLenum srcFormat : {GL_RGBA32F, GL_RGBA16F, GL_R32F})
    {
        GLFramebuffer srcFBO;
        GLTexture srcTexture;
        glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
        glBindTexture(GL_TEXTURE_2D, srcTexture);
        glTexStorage2D(GL_TEXTURE_2D, 1, srcFormat, kBlitPatternWidth, kBlitPatternHeight);
        if (srcFormat == GL_RGBA16F)
        {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kBlitPatternWidth, kBlitPatternHeight, GL_RGBA,
                            GL_HALF_FLOAT, halfPatternData.data());
        }
        else
        {
            const bool isRed = srcFormat == GL_R32F;
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kBlitPatternWidth, kBlitPatternHeight,
                            isRed ? GL_RED : GL_RGBA, GL_FLOAT,
                            isRed ? redPatternData.data() : patternData.data());
        }
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, srcTexture, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        ASSERT_GL_NO_ERROR();

        // R32F reads as (r, 0, 0, 1).
        std::vector<GLColor> formatPattern(pattern);
        if (srcFormat == GL_R32F)
        {
            for (GLColor &color : formatPattern)
            {
                color = GLColor(color.R, 0, 0, 255);
            }
        }

        for (GLenum filter : {GL_NEAREST, GL_LINEAR})
        {
            for (const BlitCase &blit : kScaledBlitCases)
            {
                glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
                glClearColor(clearColor.R / 255.0f, clearColor.G / 255.0f, clearColor.B / 255.0f,
                             1.0f);
                glClear(GL_COLOR_BUFFER_BIT);
                glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
                glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0,
                                  blit.dst.y0, blit.dst.x1, blit.dst.y1, GL_COLOR_BUFFER_BIT,
                                  filter);
                ASSERT_GL_NO_ERROR();

                glBindFramebuffer(GL_READ_FRAMEBUFFER, dstFBO);
                const std::vector<GLColor> actual =
                    ReadBlitPixels(kBlitTargetWidth, kBlitTargetHeight);
                std::stringstream label;
                label << blit << " from format " << srcFormat
                      << (filter == GL_LINEAR ? " with GL_LINEAR" : "");
                if (filter == GL_NEAREST)
                {
                    ExpectBlitPixelsEqual(
                        ReferenceNearestBlit(formatPattern, kBlitPatternWidth, kBlitPatternHeight,
                                             cleared, kBlitTargetWidth, kBlitTargetHeight, blit,
                                             nullptr),
                        actual, kBlitTargetWidth, label.str());
                    continue;
                }
                const std::vector<GLColor> expected =
                    ReferenceLinearBlit(formatPattern, kBlitPatternWidth, kBlitPatternHeight,
                                        cleared, kBlitTargetWidth, kBlitTargetHeight, blit);
                size_t mismatches = 0;
                for (size_t i = 0; i < expected.size(); ++i)
                {
                    if (!actual[i].ExpectNear(expected[i], GLColor(2, 2, 2, 2)) && mismatches++ < 4)
                    {
                        ADD_FAILURE() << label.str() << ": pixel (" << i % kBlitTargetWidth << ", "
                                      << i / kBlitTargetWidth << ") is " << actual[i]
                                      << ", expected " << expected[i];
                    }
                }
                EXPECT_EQ(0u, mismatches) << label.str();
            }
        }
    }
}

// Writes per-pixel stencil values and depths into the bound framebuffer: the stencil value of a
// pixel is |stencilOf(x, y)| unless !|hasStencil|, and its depth is |depthOf(x, y)| in normalized
// device coordinates. |drawQuadAt(z)| draws a quad that covers the framebuffer at depth z.
template <typename DrawQuadAt, typename StencilOf, typename DepthOf>
void DrawBlitDepthStencilPattern(DrawQuadAt drawQuadAt,
                                 GLsizei width,
                                 GLsizei height,
                                 bool hasStencil,
                                 StencilOf stencilOf,
                                 DepthOf depthOf)
{
    glEnable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glDepthMask(GL_TRUE);
    if (hasStencil)
    {
        glEnable(GL_STENCIL_TEST);
        glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
        glStencilMask(0xFF);
    }
    for (GLint y = 0; y < height; ++y)
    {
        for (GLint x = 0; x < width; ++x)
        {
            glScissor(x, y, 1, 1);
            glStencilFunc(GL_ALWAYS, stencilOf(x, y), 0xFF);
            drawQuadAt(depthOf(x, y));
        }
    }
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
}

// Reads the stencil values of the bound framebuffer through its color buffer: one additive draw
// per stencil bit puts the stencil value in the red channel. Without |hasStencil|, the red channel
// is 0.
//
// The depth is read into the green channel. With |exactDepths|, one draw per depth in it, with the
// GL_EQUAL depth test, adds the index of the depth plus 1, so that the green channel is 0 for a
// depth that isn't in |exactDepths|. Without it, the green channel is 0 for a depth of at most 0.5,
// 1 for at most 0.9 and 2 above that.
//
// |drawQuadAt| is as above, with |program|, whose color is the uniform at |colorLoc|.
template <typename DrawQuadAt>
std::vector<GLColor> ReadBlitDepthStencilAsColor(DrawQuadAt drawQuadAt,
                                                 GLuint program,
                                                 GLint colorLoc,
                                                 bool hasStencil,
                                                 const std::vector<float> *exactDepths,
                                                 GLsizei width,
                                                 GLsizei height)
{
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glUseProgram(program);

    glEnable(GL_STENCIL_TEST);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    for (GLuint bit = 0; hasStencil && bit < 8; ++bit)
    {
        glStencilFunc(GL_EQUAL, 1u << bit, 1u << bit);
        glUniform4f(colorLoc, (1u << bit) / 255.0f, 0.0f, 0.0f, 0.0f);
        drawQuadAt(0.0f);
    }
    glDisable(GL_STENCIL_TEST);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    if (exactDepths)
    {
        glDepthFunc(GL_EQUAL);
        for (size_t i = 0; i < exactDepths->size(); ++i)
        {
            glUniform4f(colorLoc, 0.0f, (i + 1) / 255.0f, 0.0f, 0.0f);
            drawQuadAt((*exactDepths)[i]);
        }
    }
    else
    {
        glDepthFunc(GL_LESS);
        glUniform4f(colorLoc, 0.0f, 1.0f / 255.0f, 0.0f, 0.0f);
        // Window depths 0.5 and 0.9.
        drawQuadAt(0.0f);
        drawQuadAt(0.8f);
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);

    return ReadBlitPixels(width, height);
}

// Test scaled, flipped, clipped and scissored depth and stencil blits pixel by pixel. Every source
// pixel has another depth, and the destination depths must equal them exactly.
TEST_P(BlitFramebufferTest, ScaledDepthStencilBlitsPixelByPixel)
{
    ANGLE_GL_PROGRAM(drawColor, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    GLint colorLoc = glGetUniformLocation(drawColor, essl1_shaders::ColorUniform());
    ASSERT_NE(-1, colorLoc);
    auto drawQuadAt = [&](float z) { drawQuad(drawColor, essl1_shaders::PositionAttrib(), z); };

    constexpr GLsizei kPixelCount = kBlitPatternWidth * kBlitPatternHeight;
    std::vector<float> depths(kPixelCount);
    for (GLsizei i = 0; i < kPixelCount; ++i)
    {
        depths[i] = -0.9f + 1.8f * i / (kPixelCount - 1);
    }
    auto stencilOf = [](GLint x, GLint y) { return (x * kBlitPatternHeight + y + 1) & 0xFF; };
    auto depthOf   = [&](GLint x, GLint y) { return depths[y * kBlitPatternWidth + x]; };

    struct Format
    {
        GLenum format;
        GLenum attachment;
        bool hasStencil;
    };
    constexpr Format kFormats[] = {
        {GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL_ATTACHMENT, true},
        {GL_DEPTH_COMPONENT32F, GL_DEPTH_ATTACHMENT, false},
    };

    for (const Format &format : kFormats)
    {
        GLFramebuffer srcFBO;
        GLRenderbuffer srcColor, srcDepthStencil;
        glBindFramebuffer(GL_FRAMEBUFFER, srcFBO);
        glBindRenderbuffer(GL_RENDERBUFFER, srcColor);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kBlitPatternWidth, kBlitPatternHeight);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, srcColor);
        glBindRenderbuffer(GL_RENDERBUFFER, srcDepthStencil);
        glRenderbufferStorage(GL_RENDERBUFFER, format.format, kBlitPatternWidth,
                              kBlitPatternHeight);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, format.attachment, GL_RENDERBUFFER,
                                  srcDepthStencil);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        glViewport(0, 0, kBlitPatternWidth, kBlitPatternHeight);
        glUseProgram(drawColor);
        DrawBlitDepthStencilPattern(drawQuadAt, kBlitPatternWidth, kBlitPatternHeight,
                                    format.hasStencil, stencilOf, depthOf);
        ASSERT_GL_NO_ERROR();

        // The expected result of reading the source with ReadBlitDepthStencilAsColor.
        std::vector<GLColor> pattern(kPixelCount);
        for (GLint y = 0; y < kBlitPatternHeight; ++y)
        {
            for (GLint x = 0; x < kBlitPatternWidth; ++x)
            {
                pattern[y * kBlitPatternWidth + x] = MakeGLColor(
                    format.hasStencil ? stencilOf(x, y) : 0, y * kBlitPatternWidth + x + 1, 0, 0);
            }
        }

        GLFramebuffer dstFBO;
        GLRenderbuffer dstColor, dstDepthStencil;
        glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
        glBindRenderbuffer(GL_RENDERBUFFER, dstColor);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kBlitTargetWidth, kBlitTargetHeight);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, dstColor);
        glBindRenderbuffer(GL_RENDERBUFFER, dstDepthStencil);
        glRenderbufferStorage(GL_RENDERBUFFER, format.format, kBlitTargetWidth, kBlitTargetHeight);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, format.attachment, GL_RENDERBUFFER,
                                  dstDepthStencil);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        // Cleared to stencil 200 and depth 1.0, which isn't any of the source depths.
        const std::vector<GLColor> cleared(kBlitTargetWidth * kBlitTargetHeight,
                                           GLColor(format.hasStencil ? 200 : 0, 0, 0, 0));
        constexpr BlitCorners kScissor = {6, 4, 25, 11};
        const GLbitfield mask =
            GL_DEPTH_BUFFER_BIT | (format.hasStencil ? GL_STENCIL_BUFFER_BIT : 0);

        std::vector<BlitCase> cases(std::begin(kScaledBlitCases), std::end(kScaledBlitCases));
        cases.insert(cases.end(), std::begin(kClippedBlitCases), std::end(kClippedBlitCases));
        for (bool scissored : {false, true})
        {
            for (const BlitCase &blit : cases)
            {
                glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
                glViewport(0, 0, kBlitTargetWidth, kBlitTargetHeight);
                glClearDepthf(1.0f);
                glClearStencil(200);
                glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

                if (scissored)
                {
                    glEnable(GL_SCISSOR_TEST);
                    glScissor(kScissor.x0, kScissor.y0, kScissor.x1 - kScissor.x0,
                              kScissor.y1 - kScissor.y0);
                }
                glBindFramebuffer(GL_READ_FRAMEBUFFER, srcFBO);
                glBlitFramebuffer(blit.src.x0, blit.src.y0, blit.src.x1, blit.src.y1, blit.dst.x0,
                                  blit.dst.y0, blit.dst.x1, blit.dst.y1, mask, GL_NEAREST);
                glDisable(GL_SCISSOR_TEST);
                ASSERT_GL_NO_ERROR();

                glBindFramebuffer(GL_FRAMEBUFFER, dstFBO);
                std::stringstream label;
                label << blit << (scissored ? " with scissor" : "") << ", format " << format.format;
                ExpectBlitPixelsEqual(
                    ReferenceNearestBlit(pattern, kBlitPatternWidth, kBlitPatternHeight, cleared,
                                         kBlitTargetWidth, kBlitTargetHeight, blit,
                                         scissored ? &kScissor : nullptr),
                    ReadBlitDepthStencilAsColor(drawQuadAt, drawColor, colorLoc, format.hasStencil,
                                                &depths, kBlitTargetWidth, kBlitTargetHeight),
                    kBlitTargetWidth, label.str());
            }
        }
    }
}

// Test that a depth blit keeps the stencil values and a stencil blit keeps the depth values, and
// that blits of part of a depth-only buffer work.
TEST_P(BlitFramebufferTest, PartialDepthOrStencilBlits)
{
    ANGLE_GL_PROGRAM(drawColor, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    GLint colorLoc = glGetUniformLocation(drawColor, essl1_shaders::ColorUniform());
    ASSERT_NE(-1, colorLoc);
    auto drawQuadAt = [&](float z) { drawQuad(drawColor, essl1_shaders::PositionAttrib(), z); };

    constexpr GLsizei kSize = 16;
    struct Format
    {
        GLenum format;
        GLenum attachment;
        bool hasStencil;
    };
    constexpr Format kFormats[] = {
        {GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL_ATTACHMENT, true},
        {GL_DEPTH_COMPONENT16, GL_DEPTH_ATTACHMENT, false},
        {GL_DEPTH_COMPONENT24, GL_DEPTH_ATTACHMENT, false},
        {GL_DEPTH_COMPONENT32F, GL_DEPTH_ATTACHMENT, false},
    };

    for (const Format &format : kFormats)
    {
        GLFramebuffer fbos[2];
        GLRenderbuffer colors[2], depthStencils[2];
        for (int i = 0; i < 2; ++i)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, fbos[i]);
            glBindRenderbuffer(GL_RENDERBUFFER, colors[i]);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kSize, kSize);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                      colors[i]);
            glBindRenderbuffer(GL_RENDERBUFFER, depthStencils[i]);
            glRenderbufferStorage(GL_RENDERBUFFER, format.format, kSize, kSize);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, format.attachment, GL_RENDERBUFFER,
                                      depthStencils[i]);
            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
            // The source has depth 0.25 and stencil 0x5A, the destination depth 1.0 and stencil
            // 200.
            glClearDepthf(i == 0 ? 0.25f : 1.0f);
            glClearStencil(i == 0 ? 0x5A : 200);
            glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        }
        glViewport(0, 0, kSize, kSize);

        auto expectDepthStencil = [&](GLint x, GLint stencil, GLint depthLevel, const char *what) {
            const std::vector<GLColor> actual = ReadBlitDepthStencilAsColor(
                drawQuadAt, drawColor, colorLoc, format.hasStencil, nullptr, kSize, kSize);
            for (GLint y = 0; y < kSize; ++y)
            {
                const GLColor &pixel = actual[y * kSize + x];
                EXPECT_EQ(format.hasStencil ? stencil : 0, pixel.R)
                    << what << ", format " << format.format << " pixel (" << x << ", " << y << ")";
                EXPECT_EQ(depthLevel, pixel.G)
                    << what << ", format " << format.format << " pixel (" << x << ", " << y << ")";
            }
        };

        // Blit the depth of the left half to the right half.
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbos[0]);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbos[1]);
        glBlitFramebuffer(0, 0, kSize / 2, kSize, kSize / 2, 0, kSize, kSize, GL_DEPTH_BUFFER_BIT,
                          GL_NEAREST);
        ASSERT_GL_NO_ERROR();
        glBindFramebuffer(GL_FRAMEBUFFER, fbos[1]);
        expectDepthStencil(kSize / 2 - 1, 200, 2, "left of the depth blit");
        expectDepthStencil(kSize / 2, 200, 0, "right of the depth blit");

        if (!format.hasStencil)
        {
            continue;
        }

        // Blit the stencil of the right half to the left half.
        glClearDepthf(1.0f);
        glClear(GL_DEPTH_BUFFER_BIT);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbos[0]);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbos[1]);
        glBlitFramebuffer(kSize / 2, 0, kSize, kSize, 0, 0, kSize / 2, kSize, GL_STENCIL_BUFFER_BIT,
                          GL_NEAREST);
        ASSERT_GL_NO_ERROR();
        glBindFramebuffer(GL_FRAMEBUFFER, fbos[1]);
        expectDepthStencil(kSize / 2 - 1, 0x5A, 2, "left of the stencil blit");
        expectDepthStencil(kSize / 2, 200, 2, "right of the stencil blit");
    }
}

// Test that glBlitFramebuffer works when the framebuffer attachment level is not zero.  At the same
// time, the texture's base level is also non-zero.
TEST_P(BlitFramebufferTestES31, BlitNonZeroLevelSource)
{
    GLFramebuffer readFbo, drawFbo;
    GLTexture readColor, drawColor;

    glBindTexture(GL_TEXTURE_2D, readColor);
    glTexStorage2D(GL_TEXTURE_2D, 5, GL_RGBA8, 128, 64);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);

    glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, readColor, 3);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    ANGLE_GL_PROGRAM(blueProgram, essl1_shaders::vs::Simple(), essl1_shaders::fs::Blue());
    drawQuad(blueProgram, std::string(essl1_shaders::PositionAttrib()), 0.0f);
    ASSERT_GL_NO_ERROR();
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);

    glBindTexture(GL_TEXTURE_2D, drawColor);
    glTexStorage2D(GL_TEXTURE_2D, 6, GL_RGBA8, 64, 128);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 2);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, drawColor, 5);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_DRAW_FRAMEBUFFER);

    // Blit 1-to-1
    glBlitFramebuffer(0, 0, 1, 1, 0, 0, 1, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, drawFbo);
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::blue);
    ASSERT_GL_NO_ERROR();

    // Blit with stretch
    glBindFramebuffer(GL_READ_FRAMEBUFFER, readFbo);
    glBlitFramebuffer(0, 0, 1, 2, 0, 0, 3, 4, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, drawFbo);
    EXPECT_PIXEL_RECT_EQ(0, 0, 2, 3, GLColor::blue);
    ASSERT_GL_NO_ERROR();
}

// Use this to select which configurations (e.g. which renderer, which GLES major version) these
// tests should be run against.
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(BlitFramebufferANGLETest);
ANGLE_INSTANTIATE_TEST_ES2_AND(BlitFramebufferANGLETest,
                               ES2_D3D11_PRESENT_PATH_FAST(),
                               ES3_OPENGL(),
                               ES3_VULKAN(),
                               ES3_VULKAN().enable(Feature::EmulatedPrerotation90),
                               ES3_VULKAN().enable(Feature::EmulatedPrerotation180),
                               ES3_VULKAN().enable(Feature::EmulatedPrerotation270),
                               ES3_VULKAN()
                                   .disable(Feature::SupportsExtendedDynamicState)
                                   .disable(Feature::SupportsExtendedDynamicState2),
                               ES3_VULKAN().disable(Feature::SupportsExtendedDynamicState2),
                               ES2_METAL().disable(Feature::HasShaderStencilOutput));

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(BlitFramebufferTest);
ANGLE_INSTANTIATE_TEST_ES3_AND(BlitFramebufferTest,
                               ES3_VULKAN().enable(Feature::EmulatedPrerotation90),
                               ES3_VULKAN().enable(Feature::EmulatedPrerotation180),
                               ES3_VULKAN().enable(Feature::EmulatedPrerotation270),
                               ES3_VULKAN()
                                   .disable(Feature::SupportsExtendedDynamicState)
                                   .disable(Feature::SupportsExtendedDynamicState2),
                               ES3_VULKAN().disable(Feature::SupportsExtendedDynamicState2),
                               ES3_METAL().disable(Feature::HasShaderStencilOutput));

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(BlitFramebufferTestES31);
ANGLE_INSTANTIATE_TEST_ES31(BlitFramebufferTestES31);
}  // namespace
