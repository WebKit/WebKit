//
// Copyright 2021 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// ImageTestMetal:
//   Tests the correctness of eglImage with native Metal texture extensions.
//

#include "test_utils/ANGLETest.h"

#include "common/mathutil.h"
#include "common/unsafe_buffers.h"
#include "test_utils/gl_raii.h"
#include "util/EGLWindow.h"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreVideo/CoreVideo.h>
#if TARGET_OS_OSX
#    include <IOSurface/IOSurface.h>
#else
#    include <IOSurface/IOSurfaceRef.h>
#endif
#include <Metal/Metal.h>
#include <span>

namespace angle
{
namespace
{
constexpr char kOESExt[]                      = "GL_OES_EGL_image";
constexpr char kBaseExt[]                     = "EGL_KHR_image_base";
constexpr char kDeviceMtlExt[]                = "EGL_ANGLE_device_metal";
constexpr char kEGLMtlImageNativeTextureExt[] = "EGL_ANGLE_metal_texture_client_buffer";
constexpr EGLint kDefaultAttribs[]            = {
    EGL_NONE,
};

template <typename T>
class ScopedMetalObjectRef : angle::NonCopyable
{
  public:
    ScopedMetalObjectRef() = default;

    explicit ScopedMetalObjectRef(T &&surface) : mObject(surface) {}

    ~ScopedMetalObjectRef()
    {
        if (mObject)
        {
            release();
            mObject = nil;
        }
    }

    T get() const { return mObject; }

    operator bool() const { return !!mObject; }

    // auto cast to T
    operator T() const { return mObject; }
    ScopedMetalObjectRef(const ScopedMetalObjectRef &other)
    {
        if (mObject)
        {
            release();
        }
        mObject = other.mObject;
    }

    explicit ScopedMetalObjectRef(ScopedMetalObjectRef &&other)
    {
        if (mObject)
        {
            release();
        }
        mObject       = other.mObject;
        other.mObject = nil;
    }

    ScopedMetalObjectRef &operator=(ScopedMetalObjectRef &&other)
    {
        if (mObject)
        {
            release();
        }
        mObject       = other.mObject;
        other.mObject = nil;

        return *this;
    }

    ScopedMetalObjectRef &operator=(const ScopedMetalObjectRef &other)
    {
        if (mObject)
        {
            release();
        }
        mObject = other.mObject;

        return *this;
    }

  private:
    void release()
    {
#if !__has_feature(objc_arc)
        [mObject release];
#endif
    }

    T mObject = nil;
};

using ScopedMetalTextureRef      = ScopedMetalObjectRef<id<MTLTexture>>;
using ScopedMetalBufferRef       = ScopedMetalObjectRef<id<MTLBuffer>>;
using ScopedMetalCommandQueueRef = ScopedMetalObjectRef<id<MTLCommandQueue>>;

}  // anonymous namespace

bool IsDepthOrStencil(MTLPixelFormat format)
{
    switch (format)
    {
        case MTLPixelFormatDepth16Unorm:
        case MTLPixelFormatDepth32Float:
        case MTLPixelFormatStencil8:
#if TARGET_OS_OSX || TARGET_OS_MACCATALYST
        case MTLPixelFormatDepth24Unorm_Stencil8:
#endif
        case MTLPixelFormatDepth32Float_Stencil8:
        case MTLPixelFormatX32_Stencil8:
#if TARGET_OS_OSX || TARGET_OS_MACCATALYST
        case MTLPixelFormatX24_Stencil8:
#endif
            return true;

        default:
            return false;
    }
}

ScopedMetalTextureRef CreateMetalTexture2D(id<MTLDevice> deviceMtl,
                                           int width,
                                           int height,
                                           MTLPixelFormat format,
                                           int arrayLength)
{
    @autoreleasepool
    {
        MTLTextureDescriptor *desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                        width:width
                                                                                       height:width
                                                                                    mipmapped:NO];
        desc.usage                 = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
        if (IsDepthOrStencil(format))
        {
            desc.storageMode = MTLStorageModePrivate;
        }
        if (arrayLength)
        {
            desc.arrayLength = arrayLength;
            desc.textureType = MTLTextureType2DArray;
        }
        ScopedMetalTextureRef re([deviceMtl newTextureWithDescriptor:desc]);
        return re;
    }
}

id<MTLSharedEvent> CreateMetalSharedEvent(id<MTLDevice> deviceMtl)
{
    id<MTLSharedEvent> sharedEvent = [deviceMtl newSharedEvent];
    sharedEvent.label              = @"TestSharedEvent";
    return sharedEvent;
}

EGLSync CreateEGLSyncFromMetalSharedEvent(EGLDisplay display,
                                          id<MTLSharedEvent> sharedEvent,
                                          uint64_t signalValue,
                                          bool signaled)
{
    EGLAttrib signalValueHi            = signalValue >> 32;
    EGLAttrib signalValueLo            = signalValue & 0xffffffff;
    std::vector<EGLAttrib> syncAttribs = {
        EGL_SYNC_METAL_SHARED_EVENT_OBJECT_ANGLE,          reinterpret_cast<EGLAttrib>(sharedEvent),
        EGL_SYNC_METAL_SHARED_EVENT_SIGNAL_VALUE_HI_ANGLE, signalValueHi,
        EGL_SYNC_METAL_SHARED_EVENT_SIGNAL_VALUE_LO_ANGLE, signalValueLo};

    if (signaled)
    {
        syncAttribs.push_back(EGL_SYNC_CONDITION);
        syncAttribs.push_back(EGL_SYNC_METAL_SHARED_EVENT_SIGNALED_ANGLE);
    }

    syncAttribs.push_back(EGL_NONE);

    EGLSync syncWithSharedEvent =
        eglCreateSync(display, EGL_SYNC_METAL_SHARED_EVENT_ANGLE, syncAttribs.data());
    EXPECT_NE(syncWithSharedEvent, EGL_NO_SYNC);

    return syncWithSharedEvent;
}

id<MTLDevice> GetMtlDevice(EGLDisplay display)
{
    EGLAttrib angleDevice = 0;
    EGLAttrib device      = 0;
    EXPECT_EGL_TRUE(eglQueryDisplayAttribEXT(display, EGL_DEVICE_EXT, &angleDevice));

    EXPECT_EGL_TRUE(eglQueryDeviceAttribEXT(reinterpret_cast<EGLDeviceEXT>(angleDevice),
                                            EGL_METAL_DEVICE_ANGLE, &device));

    return (__bridge id<MTLDevice>)reinterpret_cast<void *>(device);
}

// Copies a slice of the texture to sliceImage with a blit in a command queue of its own.
void GetTextureSliceBytes(id<MTLTexture> texture,
                          unsigned bytesPerRow,
                          MTLRegion region,
                          unsigned mipmapLevel,
                          unsigned slice,
                          std::span<uint8_t> sliceImage)
{
    @autoreleasepool
    {
        id<MTLDevice> device = texture.device;
        ScopedMetalBufferRef readBuffer([device newBufferWithLength:sliceImage.size()
                                                            options:MTLResourceStorageModeShared]);
        ScopedMetalCommandQueueRef commandQueue([device newCommandQueue]);
        id<MTLCommandBuffer> commandBuffer    = [commandQueue commandBuffer];
        id<MTLBlitCommandEncoder> blitEncoder = [commandBuffer blitCommandEncoder];
        [blitEncoder copyFromTexture:texture
                         sourceSlice:slice
                         sourceLevel:mipmapLevel
                        sourceOrigin:region.origin
                          sourceSize:region.size
                            toBuffer:readBuffer
                   destinationOffset:0
              destinationBytesPerRow:bytesPerRow
            destinationBytesPerImage:sliceImage.size()];
        [blitEncoder endEncoding];
        [commandBuffer commit];
        [commandBuffer waitUntilCompleted];
        ANGLE_UNSAFE_TODO(memcpy(sliceImage.data(), readBuffer.get().contents, sliceImage.size()));
    }
}

bool HasImageNativeMetalTextureExt(EGLDisplay display)
{
    if (!IsMetal())
    {
        return false;
    }
    EGLAttrib angleDevice = 0;
    eglQueryDisplayAttribEXT(display, EGL_DEVICE_EXT, &angleDevice);
    if (!angleDevice)
    {
        return false;
    }
    auto extensionString = static_cast<const char *>(
        eglQueryDeviceStringEXT(reinterpret_cast<EGLDeviceEXT>(angleDevice), EGL_EXTENSIONS));
    if (ANGLE_UNSAFE_TODO(strstr(extensionString, kDeviceMtlExt)) == nullptr)
    {
        return false;
    }
    return IsEGLDisplayExtensionEnabled(display, kEGLMtlImageNativeTextureExt);
}

class ImageTestMetal : public ANGLETest<>
{
  protected:
    ImageTestMetal()
    {
        setWindowWidth(128);
        setWindowHeight(128);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setConfigDepthBits(24);
    }

    void testSetUp() override
    {
        constexpr char kVS[] = "precision highp float;\n"
                               "attribute vec4 position;\n"
                               "varying vec2 texcoord;\n"
                               "\n"
                               "void main()\n"
                               "{\n"
                               "    gl_Position = position;\n"
                               "    texcoord = (position.xy * 0.5) + 0.5;\n"
                               "    texcoord.y = 1.0 - texcoord.y;\n"
                               "}\n";

        constexpr char kTextureFS[] = "precision highp float;\n"
                                      "uniform sampler2D tex;\n"
                                      "varying vec2 texcoord;\n"
                                      "\n"
                                      "void main()\n"
                                      "{\n"
                                      "    gl_FragColor = texture2D(tex, texcoord);\n"
                                      "}\n";

        mTextureProgram = CompileProgram(kVS, kTextureFS);
        if (mTextureProgram == 0)
        {
            FAIL() << "shader compilation failed.";
        }

        mTextureUniformLocation = glGetUniformLocation(mTextureProgram, "tex");

        ASSERT_GL_NO_ERROR();
    }

    void testTearDown() override { glDeleteProgram(mTextureProgram); }

    id<MTLDevice> getMtlDevice() { return GetMtlDevice(getEGLWindow()->getDisplay()); }

    ScopedMetalTextureRef createMtlTexture2D(int width, int height, MTLPixelFormat format)
    {
        id<MTLDevice> device = getMtlDevice();

        return CreateMetalTexture2D(device, width, height, format, 0);
    }

    ScopedMetalTextureRef createMtlTexture2DArray(int width,
                                                  int height,
                                                  int arrayLength,
                                                  MTLPixelFormat format)
    {
        id<MTLDevice> device = getMtlDevice();

        return CreateMetalTexture2D(device, width, height, format, arrayLength);
    }

    void getTextureSliceBytes(id<MTLTexture> texture,
                              unsigned bytesPerRow,
                              MTLRegion region,
                              unsigned mipmapLevel,
                              unsigned slice,
                              std::span<uint8_t> sliceImage)
    {
        GetTextureSliceBytes(texture, bytesPerRow, region, mipmapLevel, slice, sliceImage);
    }
    void sourceMetalTarget2D_helper(GLubyte data[4],
                                    const EGLint *attribs,
                                    EGLImageKHR *imageOut,
                                    GLuint *textureOut);

    void verifyResultsTexture(GLuint texture,
                              const GLubyte data[4],
                              GLenum textureTarget,
                              GLuint program,
                              GLuint textureUniform)
    {
        // Draw a quad with the target texture
        glUseProgram(program);
        glBindTexture(textureTarget, texture);
        glUniform1i(textureUniform, 0);

        drawQuad(program, "position", 0.5f);

        // Expect that the rendered quad has the same color as the source texture
        ANGLE_UNSAFE_TODO(EXPECT_PIXEL_NEAR(0, 0, data[0], data[1], data[2], data[3], 1.0));
    }

    void verifyResults2D(GLuint texture, const GLubyte data[4])
    {
        verifyResultsTexture(texture, data, GL_TEXTURE_2D, mTextureProgram,
                             mTextureUniformLocation);
    }

    void drawColorQuad(GLColor color)
    {
        ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
        glUseProgram(program);
        GLint colorUniformLocation =
            glGetUniformLocation(program, angle::essl1_shaders::ColorUniform());
        ASSERT_NE(colorUniformLocation, -1);
        glUniform4fv(colorUniformLocation, 1, color.toNormalizedVector().data());
        drawQuad(program, essl1_shaders::PositionAttrib(), 0);
        glUseProgram(0);
    }

    bool hasDepth24Stencil8PixelFormat()
    {
    #if TARGET_OS_OSX || TARGET_OS_MACCATALYST
        id<MTLDevice> device = getMtlDevice();
        return device.depth24Stencil8PixelFormatSupported;
    #else
        return false;
    #endif
    }

    bool hasImageNativeMetalTextureExt() const
    {
        return HasImageNativeMetalTextureExt(getEGLWindow()->getDisplay());
    }

    bool hasOESExt() const { return IsGLExtensionEnabled(kOESExt); }

    bool hasBaseExt() const
    {
        return IsEGLDisplayExtensionEnabled(getEGLWindow()->getDisplay(), kBaseExt);
    }

    GLuint mTextureProgram;
    GLint mTextureUniformLocation;
};

void ImageTestMetal::sourceMetalTarget2D_helper(GLubyte data[4],
                                                const EGLint *attribs,
                                                EGLImageKHR *imageOut,
                                                GLuint *textureOut)
{
    EGLWindow *window = getEGLWindow();

    // Create MTLTexture
    ScopedMetalTextureRef textureMtl = createMtlTexture2D(1, 1, MTLPixelFormatRGBA8Unorm);

    // Create image
    EGLImageKHR image =
        eglCreateImageKHR(window->getDisplay(), EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs);
    ASSERT_EGL_SUCCESS();

    // Write the data to the MTLTexture
    [textureMtl replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                  mipmapLevel:0
                        slice:0
                    withBytes:data
                  bytesPerRow:4
                bytesPerImage:0];

    // Create a texture target to bind the egl image
    GLuint target;
    glGenTextures(1, &target);
    glBindTexture(GL_TEXTURE_2D, target);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);

    *imageOut   = image;
    *textureOut = target;
}

// Test that trying to set renderbuffer storage without a renderbuffer is an error.
TEST_P(ImageTestMetal, RenderbufferStorageNoRenderbufferIsError)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());

    EGLDisplay display = getEGLWindow()->getDisplay();

    const int bufferSize = 32;
    ScopedMetalTextureRef textureMtl =
        createMtlTexture2DArray(bufferSize, bufferSize, 1, MTLPixelFormatDepth32Float_Stencil8);
    const EGLint attribs[] = {EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_DEPTH24_STENCIL8, EGL_NONE};
    EGLImageKHR image =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs);
    EXPECT_EGL_SUCCESS();
    EXPECT_NE(image, nullptr);

    glEGLImageTargetRenderbufferStorageOES(GL_RENDERBUFFER, image);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    GLRenderbuffer depthStencilBuffer;
    glBindRenderbuffer(GL_RENDERBUFFER, depthStencilBuffer);
    glEGLImageTargetRenderbufferStorageOES(GL_RENDERBUFFER, image);
    EXPECT_GL_NO_ERROR();
}

// Testing source metal EGL image, target 2D texture
TEST_P(ImageTestMetal, SourceMetalTarget2D)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());

    EGLWindow *window = getEGLWindow();

    // Create the Image
    EGLImageKHR image;
    GLuint texTarget;
    GLubyte data[4] = {7, 51, 197, 231};
    sourceMetalTarget2D_helper(data, kDefaultAttribs, &image, &texTarget);

    // Use texture target bound to egl image as source and render to framebuffer
    // Verify that data in framebuffer matches that in the egl image
    verifyResults2D(texTarget, data);

    // Clean up
    eglDestroyImageKHR(window->getDisplay(), image);
    glDeleteTextures(1, &texTarget);
}

// Create source metal EGL image, target 2D texture, then trigger texture respecification.
TEST_P(ImageTestMetal, SourceMetal2DTargetTextureRespecifySize)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());

    EGLWindow *window = getEGLWindow();

    // Create the Image
    EGLImageKHR image;
    GLuint texTarget;
    GLubyte data[4] = {7, 51, 197, 231};
    sourceMetalTarget2D_helper(data, kDefaultAttribs, &image, &texTarget);

    // Use texture target bound to egl image as source and render to framebuffer
    // Verify that data in framebuffer matches that in the egl image
    verifyResults2D(texTarget, data);

    // Respecify texture size and verify results
    std::array<GLubyte, 16> referenceColor;
    referenceColor.fill(127);
    glBindTexture(GL_TEXTURE_2D, texTarget);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 referenceColor.data());
    glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 referenceColor.data());
    ASSERT_GL_NO_ERROR();

    // Expect that the target texture has the reference color values
    verifyResults2D(texTarget, referenceColor.data());

    // Clean up
    eglDestroyImageKHR(window->getDisplay(), image);
    glDeleteTextures(1, &texTarget);
}

// Tests that OpenGL can sample from a texture bound with Metal texture slice.
TEST_P(ImageTestMetal, SourceMetalTarget2DArray)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());
    ScopedMetalTextureRef textureMtl = createMtlTexture2DArray(1, 1, 3, MTLPixelFormatRGBA8Unorm);

    GLubyte data0[4] = {93, 83, 75, 128};
    [textureMtl replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                  mipmapLevel:0
                        slice:0
                    withBytes:data0
                  bytesPerRow:4
                bytesPerImage:4];
    GLubyte data1[4] = {7, 51, 197, 231};
    [textureMtl replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                  mipmapLevel:0
                        slice:1
                    withBytes:data1
                  bytesPerRow:4
                bytesPerImage:4];
    GLubyte data2[4] = {33, 51, 44, 33};
    [textureMtl replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                  mipmapLevel:0
                        slice:2
                    withBytes:data2
                  bytesPerRow:4
                bytesPerImage:4];

    EGLDisplay display = getEGLWindow()->getDisplay();
    EGLImageKHR image0 =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), nullptr);
    ASSERT_EGL_SUCCESS();
    const EGLint attribs1[] = {EGL_METAL_TEXTURE_ARRAY_SLICE_ANGLE, 1, EGL_NONE};
    EGLImageKHR image1 =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs1);
    ASSERT_EGL_SUCCESS();
    const EGLint attribs2[] = {EGL_METAL_TEXTURE_ARRAY_SLICE_ANGLE, 2, EGL_NONE};
    EGLImageKHR image2 =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs2);
    ASSERT_EGL_SUCCESS();

    GLTexture targetTexture;
    glBindTexture(GL_TEXTURE_2D, targetTexture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image0);
    verifyResults2D(targetTexture, data0);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image1);
    verifyResults2D(targetTexture, data1);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image2);
    verifyResults2D(targetTexture, data2);
    eglDestroyImageKHR(display, image0);
    eglDestroyImageKHR(display, image1);
    eglDestroyImageKHR(display, image2);
    EXPECT_GL_NO_ERROR();
    EXPECT_EGL_SUCCESS();
}

// Test that bound slice to EGLImage is not affected by releasing the source texture.
TEST_P(ImageTestMetal, SourceMetalTarget2DArrayReleasedSourceOk)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());
    ScopedMetalTextureRef textureMtl = createMtlTexture2DArray(1, 1, 3, MTLPixelFormatRGBA8Unorm);

    GLubyte data1[4] = {7, 51, 197, 231};
    [textureMtl replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                  mipmapLevel:0
                        slice:1
                    withBytes:data1
                  bytesPerRow:4
                bytesPerImage:4];

    EGLDisplay display      = getEGLWindow()->getDisplay();
    const EGLint attribs1[] = {EGL_METAL_TEXTURE_ARRAY_SLICE_ANGLE, 1, EGL_NONE};
    EGLImageKHR image1 =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs1);
    ASSERT_EGL_SUCCESS();
    // This is being tested: release the source texture but the slice keeps working.
    textureMtl = {};
    GLTexture targetTexture;
    glBindTexture(GL_TEXTURE_2D, targetTexture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image1);
    verifyResults2D(targetTexture, data1);
    eglDestroyImageKHR(display, image1);
    EXPECT_GL_NO_ERROR();
    EXPECT_EGL_SUCCESS();
}

// Tests that OpenGL can draw to a texture bound with Metal texture.
TEST_P(ImageTestMetal, DrawMetalTarget2D)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());

    EGLDisplay display = getEGLWindow()->getDisplay();

    ScopedMetalTextureRef textureMtl = createMtlTexture2D(1, 1, MTLPixelFormatRGBA8Unorm);
    [textureMtl replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                  mipmapLevel:0
                        slice:0
                    withBytes:GLColor::red.data()
                  bytesPerRow:4
                bytesPerImage:4];

    EGLImageKHR image =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), nullptr);
    ASSERT_EGL_SUCCESS();

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);

    GLFramebuffer targetFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    EXPECT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glViewport(0, 0, 1, 1);
    drawColorQuad(GLColor::magenta);
    EXPECT_GL_NO_ERROR();
    eglDestroyImageKHR(display, image);
    eglWaitUntilWorkScheduledANGLE(display);
    EXPECT_GL_NO_ERROR();
    EXPECT_EGL_SUCCESS();

    GLColor result;
    getTextureSliceBytes(textureMtl, 4, MTLRegionMake2D(0, 0, 1, 1), 0, 0, {result.data(), 4});
    EXPECT_EQ(result, GLColor::magenta);
}

// Tests that OpenGL can draw to a texture bound with Metal texture slice.
TEST_P(ImageTestMetal, DrawMetalTarget2DArray)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());

    EGLDisplay display = getEGLWindow()->getDisplay();

    ScopedMetalTextureRef textureMtl = createMtlTexture2DArray(1, 1, 2, MTLPixelFormatRGBA8Unorm);
    [textureMtl replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                  mipmapLevel:0
                        slice:0
                    withBytes:GLColor::red.data()
                  bytesPerRow:4
                bytesPerImage:4];
    [textureMtl replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                  mipmapLevel:0
                        slice:1
                    withBytes:GLColor::red.data()
                  bytesPerRow:4
                bytesPerImage:4];

    const EGLint attribs[] = {EGL_METAL_TEXTURE_ARRAY_SLICE_ANGLE, 1, EGL_NONE};
    EGLImageKHR image =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs);
    ASSERT_EGL_SUCCESS();

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
    EXPECT_GL_NO_ERROR();
    GLFramebuffer targetFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    EXPECT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glViewport(0, 0, 1, 1);
    drawColorQuad(GLColor::magenta);
    EXPECT_GL_NO_ERROR();
    eglDestroyImageKHR(display, image);
    eglWaitUntilWorkScheduledANGLE(display);
    EXPECT_GL_NO_ERROR();
    EXPECT_EGL_SUCCESS();

    GLColor result;
    getTextureSliceBytes(textureMtl, 4, MTLRegionMake2D(0, 0, 1, 1), 0, 1, {result.data(), 4});
    EXPECT_EQ(result, GLColor::magenta);
}

// Tests that OpenGL can blit to a texture bound with Metal texture slice.
TEST_P(ImageTestMetal, BlitMetalTarget2DArray)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());

    EGLDisplay display = getEGLWindow()->getDisplay();

    GLTexture colorBuffer;
    glBindTexture(GL_TEXTURE_2D, colorBuffer);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, GLColor::green.data());
    glTexSubImage2D(GL_TEXTURE_2D, 0, 1, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                    GLColor::yellow.data());
    EXPECT_GL_NO_ERROR();

    GLFramebuffer sourceFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, sourceFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorBuffer, 0);
    EXPECT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    ScopedMetalTextureRef textureMtl = createMtlTexture2DArray(1, 1, 2, MTLPixelFormatRGBA8Unorm);
    [textureMtl replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                  mipmapLevel:0
                        slice:0
                    withBytes:GLColor::red.data()
                  bytesPerRow:4
                bytesPerImage:4];
    [textureMtl replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                  mipmapLevel:0
                        slice:1
                    withBytes:GLColor::red.data()
                  bytesPerRow:4
                bytesPerImage:4];

    for (int slice = 0; slice < 2; ++slice)
    {
        const EGLint attribs[] = {EGL_METAL_TEXTURE_ARRAY_SLICE_ANGLE, slice, EGL_NONE};
        EGLImageKHR image =
            eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                              reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs);
        ASSERT_EGL_SUCCESS();

        GLTexture texture;
        glBindTexture(GL_TEXTURE_2D, texture);
        glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        verifyResults2D(texture, GLColor::red.data());
        EXPECT_GL_NO_ERROR();

        GLFramebuffer targetFbo;
        glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        EXPECT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, sourceFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, targetFbo);
        glBlitFramebufferANGLE(slice, 0, slice + 1, 1, 0, 0, 1, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        EXPECT_GL_NO_ERROR();

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        verifyResults2D(texture, slice == 0 ? GLColor::green.data() : GLColor::yellow.data());
        eglDestroyImageKHR(display, image);
        EXPECT_GL_NO_ERROR();
        EXPECT_EGL_SUCCESS();
    }
    eglWaitUntilWorkScheduledANGLE(display);
    EXPECT_EGL_SUCCESS();

    GLColor result;
    getTextureSliceBytes(textureMtl, 4, MTLRegionMake2D(0, 0, 1, 1), 0, 0, {result.data(), 4});
    EXPECT_EQ(result, GLColor::green);
    getTextureSliceBytes(textureMtl, 4, MTLRegionMake2D(0, 0, 1, 1), 0, 1, {result.data(), 4});
    EXPECT_EQ(result, GLColor::yellow);
}

// Tests that OpenGL can override the internal format for a texture bound with
// Metal texture.
TEST_P(ImageTestMetal, OverrideMetalTextureInternalFormat)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());
    ANGLE_SKIP_TEST_IF(hasDepth24Stencil8PixelFormat());

    EGLDisplay display = getEGLWindow()->getDisplay();

    // On iOS devices, GL_DEPTH24_STENCIL8 is unavailable and is interally converted into
    // GL_DEPTH32F_STENCIL8. This tests the ability to attach MTLPixelFormatDepth32Float_Stencil8
    // and have GL treat it as GL_DEPTH24_STENCIL8 instead of GL_DEPTH32F_STENCIL8.
    ScopedMetalTextureRef textureMtl =
        createMtlTexture2DArray(1, 1, 1, MTLPixelFormatDepth32Float_Stencil8);
    const EGLint attribs[] = {EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_DEPTH24_STENCIL8, EGL_NONE};
    EGLImageKHR image =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs);
    EXPECT_EGL_SUCCESS();
    EXPECT_NE(image, nullptr);
}

// Tests that OpenGL can override the internal format for a texture bound with
// Metal texture and that rendering to the texture is successful.
TEST_P(ImageTestMetal, RenderingTest)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());
    ANGLE_SKIP_TEST_IF(hasDepth24Stencil8PixelFormat());

    EGLDisplay display = getEGLWindow()->getDisplay();

    const int bufferSize = 32;
    ScopedMetalTextureRef textureMtl =
        createMtlTexture2DArray(bufferSize, bufferSize, 1, MTLPixelFormatDepth32Float_Stencil8);
    const EGLint attribs[] = {EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_DEPTH24_STENCIL8, EGL_NONE};
    EGLImageKHR image =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs);
    EXPECT_EGL_SUCCESS();
    EXPECT_NE(image, nullptr);

    GLRenderbuffer colorBuffer;
    glBindRenderbuffer(GL_RENDERBUFFER, colorBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, bufferSize, bufferSize);
    EXPECT_GL_NO_ERROR();

    GLRenderbuffer depthStencilBuffer;
    glBindRenderbuffer(GL_RENDERBUFFER, depthStencilBuffer);
    glEGLImageTargetRenderbufferStorageOES(GL_RENDERBUFFER, image);
    EXPECT_GL_NO_ERROR();

    GLFramebuffer fb;
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colorBuffer);
    if (getClientMajorVersion() >= 3)
    {
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                                  depthStencilBuffer);
    }
    else
    {
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                                  depthStencilBuffer);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                                  depthStencilBuffer);
    }

    EXPECT_GL_NO_ERROR();
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    glClearColor(1.f, 0.f, 0.f, 1.f);
    glClearDepthf(1.f);
    glClearStencil(0x55);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    EXPECT_GL_NO_ERROR();

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);

    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_EQUAL, 0x55, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glStencilMask(0xFF);

    // Draw green.
    ANGLE_GL_PROGRAM(drawGreen, essl1_shaders::vs::Simple(), essl1_shaders::fs::Green());
    drawQuad(drawGreen, essl1_shaders::PositionAttrib(), 0.95f);

    // Verify that green was drawn.
    EXPECT_PIXEL_COLOR_EQ(0, 0, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(0, bufferSize - 1, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(bufferSize - 1, 0, GLColor::green);
    EXPECT_PIXEL_COLOR_EQ(bufferSize - 1, bufferSize - 1, GLColor::green);

    eglDestroyImageKHR(display, image);
}

// Tests that OpenGL override the with a bad internal format for a texture bound
// with Metal texture fails.
TEST_P(ImageTestMetal, OverrideMetalTextureInternalFormatBadFormat)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());

    EGLDisplay display = getEGLWindow()->getDisplay();

    // On iOS devices, GL_DEPTH24_STENCIL8 is unavailable and is interally converted into
    // GL_DEPTH32F_STENCIL8. This tests the ability to attach MTLPixelFormatDepth32Float_Stencil8
    // and have GL treat it as GL_DEPTH24_STENCIL8 instead of GL_DEPTH32F_STENCIL8.
    ScopedMetalTextureRef textureMtl =
        createMtlTexture2DArray(1, 1, 1, MTLPixelFormatDepth32Float_Stencil8);
    const EGLint attribs[] = {EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_TRIANGLES, EGL_NONE};
    EGLImageKHR image =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs);
    EXPECT_EGL_ERROR(EGL_BAD_ATTRIBUTE);
    EXPECT_EQ(image, nullptr);
}

// Tests that OpenGL override the with an incompatible internal format for a texture bound
// with Metal texture fails.
TEST_P(ImageTestMetal, OverrideMetalTextureInternalFormatIncompatibleFormat)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());

    EGLDisplay display = getEGLWindow()->getDisplay();

    // On iOS devices, GL_DEPTH24_STENCIL8 is unavailable and is interally converted into
    // GL_DEPTH32F_STENCIL8. This tests the ability to attach MTLPixelFormatDepth32Float_Stencil8
    // and have GL treat it as GL_DEPTH24_STENCIL8 instead of GL_DEPTH32F_STENCIL8.
    ScopedMetalTextureRef textureMtl =
        createMtlTexture2DArray(1, 1, 1, MTLPixelFormatDepth32Float_Stencil8);
    const EGLint attribs[] = {EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_RGBA8, EGL_NONE};
    EGLImageKHR image =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs);
    EXPECT_EGL_ERROR(EGL_BAD_ATTRIBUTE);
    EXPECT_EQ(image, nullptr);
}

// Test this scenario:
// Metal and GL share the same MTL texture (called texture1).
// GL Context draws to texture1:
// - draw.
// - upload texture2
// - draw using the texture2 as source.
// - place a sync object.
//
// Metal reads the texture1:
// - wait for the shared event sync object.
// - copy the texture1 to a buffer.
// - The buffer should contain color from texture2 after being uploaded.
//
// Previously this would cause a bug in Metal backend because texture upload would
// create a new blit encoder in a middle of a render pass and the command buffer would mistrack the
// ongoing render encoder. Thus making the metal sync object being placed incorrectly.
TEST_P(ImageTestMetal, SharedEventSyncWhenThereIsTextureUploadBetweenDraws)
{
    ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
    ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());

    EGLDisplay display1 = getEGLWindow()->getDisplay();

    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3);
    ANGLE_SKIP_TEST_IF(
        !IsEGLDisplayExtensionEnabled(display1, "EGL_ANGLE_metal_shared_event_sync"));

    @autoreleasepool
    {
        // Create MTLTexture
        constexpr int kSharedTextureSize = 1024;
        ScopedMetalTextureRef textureMtl =
            createMtlTexture2D(kSharedTextureSize, kSharedTextureSize, MTLPixelFormatR32Sint);

        // Create SharedEvent
        id<MTLDevice> deviceMtl           = getMtlDevice();
        id<MTLSharedEvent> sharedEventMtl = CreateMetalSharedEvent(deviceMtl);

        // -------------------------- Metal ---------------------------
        // Create a buffer on Metal to store the final value.
        ScopedMetalBufferRef dstBuffer(
            [deviceMtl newBufferWithLength:sizeof(float) options:MTLResourceStorageModeShared]);
        ScopedMetalCommandQueueRef commandQueue([deviceMtl newCommandQueue]);
        id<MTLCommandBuffer> commandBuffer = [commandQueue commandBuffer];

        // Wait for drawing on GL context to finish on server side.
        // Note: we issue a wait even before the draw calls are issued on GL context.
        // GL context will issue a signaling later (see below).
        constexpr uint64_t kSignalValue = 0xff;
        [commandBuffer encodeWaitForEvent:sharedEventMtl value:kSignalValue];

        // Copy a pixel from texture1 to dstBuffer
        id<MTLBlitCommandEncoder> blitEncoder = [commandBuffer blitCommandEncoder];
        [blitEncoder copyFromTexture:textureMtl
                         sourceSlice:0
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(kSharedTextureSize - 1, kSharedTextureSize - 2,
                                                   0)
                          sourceSize:MTLSizeMake(1, 1, 1)
                            toBuffer:dstBuffer
                   destinationOffset:0
              destinationBytesPerRow:sizeof(float) * kSharedTextureSize
            destinationBytesPerImage:0];
        [blitEncoder endEncoding];
        [commandBuffer commit];

        // -------------------------- GL context ---------------------------
        constexpr int kNumValues = 1000;
        // A deliberately slow shader that reads a texture many times then write
        // the sum value to an ouput varible.
        constexpr char kFS[] = R"(#version 300 es
out highp ivec4 outColor;

uniform highp isampler2D u_valuesTex;

void main()
{
    highp int value = 0;
    for (int i = 0; i < 1000; ++i) {
        highp float uCoords = (float(i) + 0.5) / float(1000);
        value += textureLod(u_valuesTex, vec2(uCoords, 0.0), 0.0).r;
    }

    outColor = ivec4(value);
})";

        ANGLE_GL_PROGRAM(complexProgram, essl3_shaders::vs::Simple(), kFS);
        GLint valuesTexLocation = glGetUniformLocation(complexProgram, "u_valuesTex");
        ASSERT_NE(valuesTexLocation, -1);

        // Create the shared texture from MTLTexture.
        EGLImageKHR image =
            eglCreateImageKHR(display1, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                              reinterpret_cast<EGLClientBuffer>(textureMtl.get()), kDefaultAttribs);
        EXPECT_EGL_SUCCESS();
        GLTexture texture1;
        glBindTexture(GL_TEXTURE_2D, texture1);
        glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
        EXPECT_GL_ERROR(GL_NO_ERROR);
        glViewport(0, 0, kSharedTextureSize, kSharedTextureSize);

        // Create texture holding multiple values to be accumulated in shader.
        GLTexture texture2;
        glBindTexture(GL_TEXTURE_2D, texture2);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32I, kNumValues, 1, 0, GL_RED_INTEGER, GL_INT, nullptr);
        glFlush();
        EXPECT_GL_ERROR(GL_NO_ERROR);

        // Using GL context to draw to the texture1
        glBindTexture(GL_TEXTURE_2D, texture1);
        GLFramebuffer framebuffer1;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer1);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture1, 0);

        // First draw with initial color
        {
            constexpr char kSimpleFS[] = R"(#version 300 es
out highp ivec4 outColor;

void main()
{
    outColor = ivec4(1);
})";
            ANGLE_GL_PROGRAM(colorProgram, angle::essl3_shaders::vs::Simple(), kSimpleFS);
            drawQuad(colorProgram, angle::essl3_shaders::PositionAttrib(), 0.5f);
        }

        // Upload the texture2
        std::vector<int32_t> values(kNumValues);
        for (size_t i = 0; i < values.size(); ++i)
        {
            values[i] = i;
        }
        glBindTexture(GL_TEXTURE_2D, texture2);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kNumValues, 1, GL_RED_INTEGER, GL_INT,
                        values.data());

        // 2nd draw call draw the texture2 to texture1.
        glUseProgram(complexProgram);
        drawQuad(complexProgram, angle::essl1_shaders::PositionAttrib(), 0.5f);

        // Place a sync object on GL context's commands stream.
        EGLSync syncGL = CreateEGLSyncFromMetalSharedEvent(display1, sharedEventMtl, kSignalValue,
                                                           /*signaled=*/false);
        glFlush();

        // -------------------------- Metal ---------------------------
        [commandBuffer waitUntilCompleted];

        // Read dstBuffer
        const int32_t kExpectedSum = kNumValues * (kNumValues - 1) / 2;
        int32_t *mappedInts        = static_cast<int32_t *>(dstBuffer.get().contents);
        EXPECT_EQ(mappedInts[0], kExpectedSum);

        eglDestroySync(display1, syncGL);
        eglDestroyImage(display1, image);

    }  // @autoreleasepool
}

class ImageClearTestMetal : public ImageTestMetal
{
  protected:
    ImageClearTestMetal() : ImageTestMetal() {}

    void RunUnsizedClearTest(MTLPixelFormat format)
    {
        ANGLE_SKIP_TEST_IF(!hasOESExt() || !hasBaseExt());
        ANGLE_SKIP_TEST_IF(!hasImageNativeMetalTextureExt());

        EGLWindow *window  = getEGLWindow();
        EGLDisplay display = window->getDisplay();

        window->makeCurrent();

        const GLint bufferSize = 32;
        ScopedMetalTextureRef textureMtl =
            createMtlTexture2DArray(bufferSize, bufferSize, 1, format);
        EXPECT_TRUE(textureMtl);

        EGLint internalFormat = GL_NONE;
        switch (format)
        {
            case MTLPixelFormatR8Unorm:
            case MTLPixelFormatR16Unorm:
                internalFormat = GL_RED_EXT;
                break;
            case MTLPixelFormatRG8Unorm:
            case MTLPixelFormatRG16Unorm:
                internalFormat = GL_RG_EXT;
                break;
            case MTLPixelFormatRGBA8Unorm:
            case MTLPixelFormatRGBA16Float:
            case MTLPixelFormatRGB10A2Unorm:
                internalFormat = GL_RGBA;
                break;
            case MTLPixelFormatRGBA8Unorm_sRGB:
                internalFormat = GL_SRGB_ALPHA_EXT;
                break;
            case MTLPixelFormatBGRA8Unorm:
                internalFormat = GL_BGRA_EXT;
                break;
            default:
                break;
        }

        const EGLint attribs[] = {EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, internalFormat, EGL_NONE};

        EGLImageKHR image =
            eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                              reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs);
        ASSERT_EGL_SUCCESS();
        ASSERT_NE(image, EGL_NO_IMAGE_KHR);

        GLTexture texture;
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        EXPECT_GL_NO_ERROR();

        glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
        EXPECT_GL_NO_ERROR();

        GLFramebuffer fbo;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        EXPECT_EQ(glCheckFramebufferStatus(GL_FRAMEBUFFER),
                  static_cast<unsigned>(GL_FRAMEBUFFER_COMPLETE));
        EXPECT_GL_NO_ERROR();

        glViewport(0, 0, static_cast<GLsizei>(bufferSize), static_cast<GLsizei>(bufferSize));
        glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ASSERT_GL_NO_ERROR();

        if (format == MTLPixelFormatRGBA16Float)
        {
            EXPECT_PIXEL_32F_EQ(bufferSize / 2, bufferSize / 2, 1.0f, 1.0f, 1.0f, 1.0f);
        }
        else if (format == MTLPixelFormatR16Unorm)
        {
            EXPECT_PIXEL_16_NEAR(bufferSize / 2, bufferSize / 2, 65535, 0, 0, 65535, 0);
        }
        else if (format == MTLPixelFormatRG16Unorm)
        {
            EXPECT_PIXEL_16_NEAR(bufferSize / 2, bufferSize / 2, 65535, 65535, 0, 65535, 0);
        }
        else
        {
            GLuint readColor[4] = {0, 0, 0, 255};
            switch (format)
            {
                case MTLPixelFormatR8Unorm:
                    readColor[0] = 255;
                    break;
                case MTLPixelFormatRG8Unorm:
                    readColor[0] = readColor[1] = 255;
                    break;
                case MTLPixelFormatRGBA8Unorm:
                case MTLPixelFormatRGB10A2Unorm:
                case MTLPixelFormatRGBA16Float:
                case MTLPixelFormatRGBA8Unorm_sRGB:
                case MTLPixelFormatBGRA8Unorm:
                    readColor[0] = readColor[1] = readColor[2] = 255;
                    break;
                default:
                    break;
            }
            // Read back as GL_UNSIGNED_BYTE even though the texture might have more than 8bpc.
            EXPECT_PIXEL_EQ(bufferSize / 2, bufferSize / 2, readColor[0], readColor[1],
                            readColor[2], readColor[3]);
        }
    }
};

TEST_P(ImageClearTestMetal, ClearUnsizedRGBA8)
{
    RunUnsizedClearTest(MTLPixelFormatRGBA8Unorm);
}

TEST_P(ImageClearTestMetal, ClearUnsizedsRGBA8)
{
    RunUnsizedClearTest(MTLPixelFormatRGBA8Unorm_sRGB);
}

TEST_P(ImageClearTestMetal, ClearUnsizedBGRA8)
{
    RunUnsizedClearTest(MTLPixelFormatBGRA8Unorm);
}

TEST_P(ImageClearTestMetal, ClearUnsizedR8)
{
    RunUnsizedClearTest(MTLPixelFormatR8Unorm);
}

TEST_P(ImageClearTestMetal, ClearUnsizedRG8)
{
    RunUnsizedClearTest(MTLPixelFormatRG8Unorm);
}

TEST_P(ImageClearTestMetal, ClearUnsizedRGB10A2)
{
    RunUnsizedClearTest(MTLPixelFormatRGB10A2Unorm);
}

TEST_P(ImageClearTestMetal, ClearUnsizedRGBAF16)
{
    RunUnsizedClearTest(MTLPixelFormatRGBA16Float);
}

TEST_P(ImageClearTestMetal, ClearUnsizedR16)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_texture_norm16"));
    RunUnsizedClearTest(MTLPixelFormatR16Unorm);
}

TEST_P(ImageClearTestMetal, ClearUnsizedRG16)
{
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled("GL_EXT_texture_norm16"));
    RunUnsizedClearTest(MTLPixelFormatRG16Unorm);
}

// With robust resource initialization, an invalidated framebuffer attachment is initialized at its
// next use. An EGLImage target that stops using the image initializes it first, because nothing
// would initialize it afterwards and the Metal texture is read outside of GL. The tests attach an
// EGLImage target of a Metal texture that holds green to a framebuffer, draw red to it, release the
// target or read it with glReadPixels, and read the Metal texture after glFinish.
namespace
{
// The kind of the EGLImage target.
enum class ImageTarget
{
    Texture,
    Renderbuffer,
};

// How the target stops using the image.
enum class ImageTargetRelease
{
    // The target is bound to another EGLImage.
    Rebind,
    // The target is given storage of its own.
    Respecify,
    // The target is deleted.
    Delete,
    // The target keeps the image, and is read with glReadPixels.
    None,
};

// What is done with the target before it is released.
enum class ImageTargetUse
{
    // A draw that covers all of the target.
    Draw,
    // A draw that covers all of the target, then glInvalidateFramebuffer or
    // glDiscardFramebufferEXT.
    DrawThenInvalidate,
};

using ImageTestMetalRobustInitParams =
    std::tuple<PlatformParameters, ImageTarget, ImageTargetRelease, ImageTargetUse>;

std::string ImageTestMetalRobustInitPrint(
    const ::testing::TestParamInfo<ImageTestMetalRobustInitParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param);
    switch (std::get<1>(info.param))
    {
        case ImageTarget::Texture:
            ss << "__TextureTarget";
            break;
        case ImageTarget::Renderbuffer:
            ss << "__RenderbufferTarget";
            break;
    }
    switch (std::get<2>(info.param))
    {
        case ImageTargetRelease::Rebind:
            ss << "__Rebind";
            break;
        case ImageTargetRelease::Respecify:
            ss << "__Respecify";
            break;
        case ImageTargetRelease::Delete:
            ss << "__Delete";
            break;
        case ImageTargetRelease::None:
            ss << "__ReadPixels";
            break;
    }
    switch (std::get<3>(info.param))
    {
        case ImageTargetUse::Draw:
            ss << "__Draw";
            break;
        case ImageTargetUse::DrawThenInvalidate:
            ss << "__DrawThenInvalidate";
            break;
    }
    return ss.str();
}

class ImageTestMetalRobustInit : public ANGLETest<ImageTestMetalRobustInitParams>
{
  protected:
    static constexpr int kSize = 4;

    ImageTestMetalRobustInit()
    {
        setWindowWidth(128);
        setWindowHeight(128);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setRobustResourceInit(true);
    }

    ImageTarget target() const { return std::get<1>(GetParam()); }
    ImageTargetRelease release() const { return std::get<2>(GetParam()); }
    ImageTargetUse use() const { return std::get<3>(GetParam()); }

    // Creates a Metal texture that holds green and an EGLImage of it.
    ScopedMetalTextureRef createGreenMetalTextureImage(EGLImageKHR *imageOut)
    {
        ScopedMetalTextureRef textureMtl = CreateMetalTexture2D(
            GetMtlDevice(getEGLWindow()->getDisplay()), kSize, kSize, MTLPixelFormatRGBA8Unorm, 0);
        std::vector<GLColor> green(kSize * kSize, GLColor::green);
        [textureMtl replaceRegion:MTLRegionMake2D(0, 0, kSize, kSize)
                      mipmapLevel:0
                            slice:0
                        withBytes:green.data()
                      bytesPerRow:kSize * 4
                    bytesPerImage:kSize * kSize * 4];
        *imageOut =
            eglCreateImageKHR(getEGLWindow()->getDisplay(), EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                              reinterpret_cast<EGLClientBuffer>(textureMtl.get()), nullptr);
        EXPECT_EGL_SUCCESS();
        EXPECT_NE(*imageOut, EGL_NO_IMAGE_KHR);
        return textureMtl;
    }

    GLColor expectedColor() const
    {
        return use() == ImageTargetUse::DrawThenInvalidate ? GLColor::transparentBlack
                                                           : GLColor::red;
    }

    // Reads the Metal texture after glFinish, and expects every pixel to be expectedColor().
    void expectMetalTextureAfterFinish(id<MTLTexture> textureMtl)
    {
        glFinish();
        std::vector<GLColor> pixels(kSize * kSize);
        GetTextureSliceBytes(textureMtl, kSize * 4, MTLRegionMake2D(0, 0, kSize, kSize), 0, 0,
                             {reinterpret_cast<uint8_t *>(pixels.data()), pixels.size() * 4});
        for (size_t i = 0; i < pixels.size(); ++i)
        {
            EXPECT_EQ(expectedColor(), pixels[i]) << "at " << (i % kSize) << ", " << (i / kSize);
        }
    }

    bool canInvalidate() const
    {
        return getClientMajorVersion() >= 3 || IsGLExtensionEnabled("GL_EXT_discard_framebuffer");
    }

    // Invalidates the color attachment of the bound framebuffer.
    void invalidateColorAttachment()
    {
        const GLenum attachment = GL_COLOR_ATTACHMENT0;
        if (getClientMajorVersion() >= 3)
        {
            glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &attachment);
        }
        else
        {
            glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &attachment);
        }
        EXPECT_GL_NO_ERROR();
    }

    void testRelease()
    {
        EGLDisplay display = getEGLWindow()->getDisplay();
        ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled(kOESExt) ||
                           !IsEGLDisplayExtensionEnabled(display, kBaseExt));
        ANGLE_SKIP_TEST_IF(!HasImageNativeMetalTextureExt(display));
        ANGLE_SKIP_TEST_IF(use() == ImageTargetUse::DrawThenInvalidate && !canInvalidate());

        EGLImageKHR image                = EGL_NO_IMAGE_KHR;
        ScopedMetalTextureRef textureMtl = createGreenMetalTextureImage(&image);

        GLuint texture      = 0;
        GLuint renderbuffer = 0;
        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        if (target() == ImageTarget::Texture)
        {
            glGenTextures(1, &texture);
            glBindTexture(GL_TEXTURE_2D, texture);
            glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        }
        else
        {
            glGenRenderbuffers(1, &renderbuffer);
            glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
            glEGLImageTargetRenderbufferStorageOES(GL_RENDERBUFFER, image);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                      renderbuffer);
        }
        ASSERT_GL_NO_ERROR();
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

        ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::Red());
        glViewport(0, 0, kSize, kSize);
        drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
        ASSERT_GL_NO_ERROR();

        if (use() == ImageTargetUse::DrawThenInvalidate)
        {
            invalidateColorAttachment();
        }

        EGLImageKHR otherImage = EGL_NO_IMAGE_KHR;
        ScopedMetalTextureRef otherTextureMtl;
        switch (release())
        {
            case ImageTargetRelease::Rebind:
                otherTextureMtl = createGreenMetalTextureImage(&otherImage);
                if (target() == ImageTarget::Texture)
                {
                    glBindTexture(GL_TEXTURE_2D, texture);
                    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, otherImage);
                }
                else
                {
                    glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
                    glEGLImageTargetRenderbufferStorageOES(GL_RENDERBUFFER, otherImage);
                }
                break;
            case ImageTargetRelease::Respecify:
                if (target() == ImageTarget::Texture)
                {
                    glBindTexture(GL_TEXTURE_2D, texture);
                    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kSize, kSize, 0, GL_RGBA,
                                 GL_UNSIGNED_BYTE, nullptr);
                }
                else
                {
                    glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
                    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA4, kSize, kSize);
                }
                break;
            case ImageTargetRelease::Delete:
                glDeleteTextures(1, &texture);
                glDeleteRenderbuffers(1, &renderbuffer);
                texture      = 0;
                renderbuffer = 0;
                break;
            case ImageTargetRelease::None:
                EXPECT_PIXEL_RECT_EQ(0, 0, kSize, kSize, expectedColor());
                break;
        }
        EXPECT_GL_NO_ERROR();

        expectMetalTextureAfterFinish(textureMtl);

        glDeleteTextures(1, &texture);
        glDeleteRenderbuffers(1, &renderbuffer);
        eglDestroyImageKHR(display, image);
        if (otherImage != EGL_NO_IMAGE_KHR)
        {
            eglDestroyImageKHR(display, otherImage);
        }
    }
};

}  // anonymous namespace

// Tests the contents of the Metal texture of an EGLImage once its target stops using it, or after
// a read through the target.
TEST_P(ImageTestMetalRobustInit, MetalTextureContents)
{
    testRelease();
}

// The tests below make an EGLImage of a Metal texture, optionally with an
// EGL_TEXTURE_INTERNAL_FORMAT_ANGLE that differs from the layout of the Metal texture, use the
// image through GL, and check the result through GL and in the bytes of the Metal texture.
// EGL_ANGLE_metal_texture_client_buffer interprets the Metal texture according to the internal
// format, so the bytes of the Metal texture are in the order of the components of the internal
// format: R, G, B, A for GL_RGBA, R, G, B, X for GL_RGBX8_ANGLE, and B, G, R, A for GL_BGRA_EXT.
// GL_RGB doesn't define an order: it is R, G, B, X, except on a Metal texture that stores B, G, R,
// A, where it is B, G, R, X. Without an internal format, they are in the order of the pixel format
// of the Metal texture. X is a byte that is not a component of the image, which reads alpha as one.
namespace
{
enum class MetalImageTextureFormat
{
    RGBA8Unorm,
    BGRA8Unorm,
    RGBA8UnormSRGB,
    BGRA8UnormSRGB,
};

// EGL_TEXTURE_INTERNAL_FORMAT_ANGLE of the image. None leaves the attribute out.
enum class MetalImageInternalFormat
{
    None,
    RGB,
    RGBA,
    BGRA,
    RGB8,
    RGBA8,
    BGRA8,
    RGBX8,
    SRGB,
    SRGBAlpha,
    SRGB8,
    SRGB8Alpha8,
};

enum class MetalImageUploadFormat
{
    RGBUnsignedByte,
    RGBAUnsignedByte,
    BGRAUnsignedByte,
    RGBUnsignedShort565,
    RGBAUnsignedShort4444,
    RGBAUnsignedShort5551,
    RGBUnsignedInt2101010Rev,
    RGBHalfFloat,
    RGBFloat,
    SRGBUnsignedByte,
    SRGBAlphaUnsignedByte,
};

enum class MetalImageUploadSource
{
    ClientMemory,
    PixelUnpackBuffer,
};

enum class MetalImageUploadRegion
{
    Full,
    Partial,
};

// Whether the context has robust resource initialization. An image whose internal format has no
// alpha initializes the alpha of the Metal texture at the first use of a target with it, and when
// it is bound to a target without it.
enum class MetalImageRobustInit
{
    Disabled,
    Enabled,
};

constexpr int kMetalImageSize = 4;

MTLPixelFormat MetalImagePixelFormat(MetalImageTextureFormat format)
{
    switch (format)
    {
        case MetalImageTextureFormat::RGBA8Unorm:
            return MTLPixelFormatRGBA8Unorm;
        case MetalImageTextureFormat::BGRA8Unorm:
            return MTLPixelFormatBGRA8Unorm;
        case MetalImageTextureFormat::RGBA8UnormSRGB:
            return MTLPixelFormatRGBA8Unorm_sRGB;
        case MetalImageTextureFormat::BGRA8UnormSRGB:
            return MTLPixelFormatBGRA8Unorm_sRGB;
    }
}

// Whether the Metal texture stores B, G, R, A.
bool IsMetalImageBGRATexture(MetalImageTextureFormat format)
{
    return format == MetalImageTextureFormat::BGRA8Unorm ||
           format == MetalImageTextureFormat::BGRA8UnormSRGB;
}

bool IsMetalImageSRGBTexture(MetalImageTextureFormat format)
{
    return format == MetalImageTextureFormat::RGBA8UnormSRGB ||
           format == MetalImageTextureFormat::BGRA8UnormSRGB;
}

GLenum MetalImageInternalFormatEnum(MetalImageInternalFormat format)
{
    switch (format)
    {
        case MetalImageInternalFormat::None:
            return GL_NONE;
        case MetalImageInternalFormat::RGB:
            return GL_RGB;
        case MetalImageInternalFormat::RGBA:
            return GL_RGBA;
        case MetalImageInternalFormat::BGRA:
            return GL_BGRA_EXT;
        case MetalImageInternalFormat::RGB8:
            return GL_RGB8;
        case MetalImageInternalFormat::RGBA8:
            return GL_RGBA8;
        case MetalImageInternalFormat::BGRA8:
            return GL_BGRA8_EXT;
        case MetalImageInternalFormat::RGBX8:
            return GL_RGBX8_ANGLE;
        case MetalImageInternalFormat::SRGB:
            return GL_SRGB_EXT;
        case MetalImageInternalFormat::SRGBAlpha:
            return GL_SRGB_ALPHA_EXT;
        case MetalImageInternalFormat::SRGB8:
            return GL_SRGB8;
        case MetalImageInternalFormat::SRGB8Alpha8:
            return GL_SRGB8_ALPHA8;
    }
}

// The sized internal format of the image, and of its target textures.
GLenum MetalImageSizedInternalFormat(MetalImageTextureFormat textureFormat,
                                     MetalImageInternalFormat internalFormat)
{
    switch (internalFormat)
    {
        case MetalImageInternalFormat::None:
            switch (textureFormat)
            {
                case MetalImageTextureFormat::RGBA8Unorm:
                    return GL_RGBA8;
                case MetalImageTextureFormat::BGRA8Unorm:
                    return GL_BGRA8_EXT;
                case MetalImageTextureFormat::RGBA8UnormSRGB:
                    return GL_SRGB8_ALPHA8;
                case MetalImageTextureFormat::BGRA8UnormSRGB:
                    return GL_BGRA8_SRGB_ANGLEX;
            }
            break;
        case MetalImageInternalFormat::RGB:
        case MetalImageInternalFormat::RGB8:
            return GL_RGB8;
        case MetalImageInternalFormat::RGBA:
        case MetalImageInternalFormat::RGBA8:
            return GL_RGBA8;
        case MetalImageInternalFormat::BGRA:
        case MetalImageInternalFormat::BGRA8:
            return GL_BGRA8_EXT;
        case MetalImageInternalFormat::RGBX8:
            return GL_RGBX8_ANGLE;
        case MetalImageInternalFormat::SRGB:
        case MetalImageInternalFormat::SRGB8:
            return GL_SRGB8;
        case MetalImageInternalFormat::SRGBAlpha:
        case MetalImageInternalFormat::SRGB8Alpha8:
            return GL_SRGB8_ALPHA8;
    }
    return GL_NONE;
}

GLenum MetalImageUploadGLFormat(MetalImageUploadFormat format)
{
    switch (format)
    {
        case MetalImageUploadFormat::RGBUnsignedByte:
        case MetalImageUploadFormat::RGBUnsignedShort565:
        case MetalImageUploadFormat::RGBUnsignedInt2101010Rev:
        case MetalImageUploadFormat::RGBHalfFloat:
        case MetalImageUploadFormat::RGBFloat:
            return GL_RGB;
        case MetalImageUploadFormat::RGBAUnsignedByte:
        case MetalImageUploadFormat::RGBAUnsignedShort4444:
        case MetalImageUploadFormat::RGBAUnsignedShort5551:
            return GL_RGBA;
        case MetalImageUploadFormat::BGRAUnsignedByte:
            return GL_BGRA_EXT;
        case MetalImageUploadFormat::SRGBUnsignedByte:
            return GL_SRGB_EXT;
        case MetalImageUploadFormat::SRGBAlphaUnsignedByte:
            return GL_SRGB_ALPHA_EXT;
    }
}

GLenum MetalImageUploadGLType(MetalImageUploadFormat format)
{
    switch (format)
    {
        case MetalImageUploadFormat::RGBUnsignedByte:
        case MetalImageUploadFormat::RGBAUnsignedByte:
        case MetalImageUploadFormat::BGRAUnsignedByte:
        case MetalImageUploadFormat::SRGBUnsignedByte:
        case MetalImageUploadFormat::SRGBAlphaUnsignedByte:
            return GL_UNSIGNED_BYTE;
        case MetalImageUploadFormat::RGBUnsignedShort565:
            return GL_UNSIGNED_SHORT_5_6_5;
        case MetalImageUploadFormat::RGBAUnsignedShort4444:
            return GL_UNSIGNED_SHORT_4_4_4_4;
        case MetalImageUploadFormat::RGBAUnsignedShort5551:
            return GL_UNSIGNED_SHORT_5_5_5_1;
        case MetalImageUploadFormat::RGBUnsignedInt2101010Rev:
            return GL_UNSIGNED_INT_2_10_10_10_REV_EXT;
        case MetalImageUploadFormat::RGBHalfFloat:
            return GL_HALF_FLOAT_OES;
        case MetalImageUploadFormat::RGBFloat:
            return GL_FLOAT;
    }
}

size_t MetalImageUploadPixelBytes(MetalImageUploadFormat format)
{
    switch (format)
    {
        case MetalImageUploadFormat::RGBUnsignedByte:
        case MetalImageUploadFormat::SRGBUnsignedByte:
            return 3;
        case MetalImageUploadFormat::RGBAUnsignedByte:
        case MetalImageUploadFormat::BGRAUnsignedByte:
        case MetalImageUploadFormat::SRGBAlphaUnsignedByte:
        case MetalImageUploadFormat::RGBUnsignedInt2101010Rev:
            return 4;
        case MetalImageUploadFormat::RGBUnsignedShort565:
        case MetalImageUploadFormat::RGBAUnsignedShort4444:
        case MetalImageUploadFormat::RGBAUnsignedShort5551:
            return 2;
        case MetalImageUploadFormat::RGBHalfFloat:
            return 6;
        case MetalImageUploadFormat::RGBFloat:
            return 12;
    }
}

// Whether glTexSubImage2D accepts the format and type for a texture of the sized internal format.
// OpenGL ES 3.0 section 3.8.5: TexSubImage2D accepts the format and type combinations of table 3.2
// for the internal format of the texture: RGB and UNSIGNED_BYTE for RGB8 and SRGB8, and RGBA and
// UNSIGNED_BYTE for RGBA8 and SRGB8_ALPHA8. OpenGL ES 2.0 applies the constraints of TexImage2D
// too, and the sized internal formats of OES_required_internalformat have the same combinations in
// its table 3.4, and RGB and UNSIGNED_INT_2_10_10_10_REV_EXT for RGB8 with
// EXT_texture_type_2_10_10_10_REV. EXT_texture_format_BGRA8888 adds BGRA_EXT and UNSIGNED_BYTE
// for BGRA8_EXT, and ANGLE_rgbx_internal_format accepts RGB and RGBA with UNSIGNED_BYTE for
// RGBX8_ANGLE. On OpenGL ES 3.0, EXT_sRGB adds SRGB_EXT for SRGB8 and SRGB_ALPHA_EXT for
// SRGB8_ALPHA8. On OpenGL ES 2.0, the format is the base format of the texture, which is RGB for
// SRGB8 and RGBA for SRGB8_ALPHA8. No format and type are valid for BGRA8_SRGB_ANGLEX.
bool IsMetalImageUploadValid(GLenum sizedInternalFormat,
                             MetalImageUploadFormat upload,
                             bool isES3,
                             bool hasRequiredInternalFormat)
{
    const GLenum format = MetalImageUploadGLFormat(upload);
    if (!isES3 && hasRequiredInternalFormat && sizedInternalFormat == GL_RGB8 &&
        upload == MetalImageUploadFormat::RGBUnsignedInt2101010Rev)
    {
        return true;
    }
    if (MetalImageUploadGLType(upload) != GL_UNSIGNED_BYTE)
    {
        return false;
    }
    switch (sizedInternalFormat)
    {
        case GL_RGB8:
            return format == GL_RGB;
        case GL_RGBA8:
            return format == GL_RGBA;
        case GL_BGRA8_EXT:
            return format == GL_BGRA_EXT;
        case GL_RGBX8_ANGLE:
            return format == GL_RGB || format == GL_RGBA;
        case GL_SRGB8:
            return format == GL_RGB || (isES3 && format == GL_SRGB_EXT);
        case GL_SRGB8_ALPHA8:
            return format == GL_RGBA || (isES3 && format == GL_SRGB_ALPHA_EXT);
        default:
            return false;
    }
}

bool MetalImageHasAlpha(GLenum sizedInternalFormat)
{
    return sizedInternalFormat == GL_RGBA8 || sizedInternalFormat == GL_BGRA8_EXT ||
           sizedInternalFormat == GL_SRGB8_ALPHA8 || sizedInternalFormat == GL_BGRA8_SRGB_ANGLEX;
}

// Whether the image has an sRGB GL format. Such images are tested by ImageTestMetalSRGB, as GL
// converts their colors.
bool IsMetalImageSRGB(MetalImageTextureFormat textureFormat,
                      MetalImageInternalFormat internalFormat)
{
    switch (MetalImageSizedInternalFormat(textureFormat, internalFormat))
    {
        case GL_SRGB8:
        case GL_SRGB8_ALPHA8:
        case GL_BGRA8_SRGB_ANGLEX:
            return true;
        default:
            return false;
    }
}

// Whether the bytes of a pixel of the Metal texture are B, G, R, A or B, G, R, X for an image of
// the Metal texture with the sized internal format.
bool IsMetalImageBGRALayout(MetalImageTextureFormat textureFormat, GLenum sizedInternalFormat)
{
    switch (sizedInternalFormat)
    {
        case GL_BGRA8_EXT:
        case GL_BGRA8_SRGB_ANGLEX:
            return true;
        case GL_RGB8:
        case GL_SRGB8:
            return IsMetalImageBGRATexture(textureFormat);
        default:
            return false;
    }
}

// The bytes of a pixel of the Metal texture that holds the color for an image of the Metal texture
// with the sized internal format.
std::array<GLubyte, 4> MetalImageBytes(MetalImageTextureFormat textureFormat,
                                       GLenum sizedInternalFormat,
                                       const GLColor &color)
{
    if (IsMetalImageBGRALayout(textureFormat, sizedInternalFormat))
    {
        return {color.B, color.G, color.R, color.A};
    }
    return {color.R, color.G, color.B, color.A};
}

GLubyte MetalImageUnorm8FromUnorm(uint32_t value, uint32_t bits)
{
    uint32_t maxValue = (1u << bits) - 1;
    return static_cast<GLubyte>((value * 255 + maxValue / 2) / maxValue);
}

// The color of a pixel inside the upload region, distinct for each channel and pixel.
GLColor MetalImageUploadColor(int index)
{
    return GLColor(static_cast<GLubyte>(0x10 + index), static_cast<GLubyte>(0x50 + index),
                   static_cast<GLubyte>(0x90 + index), static_cast<GLubyte>(0xD0 + index));
}

// The contents of the Metal texture before the upload.
const GLColor kMetalImageBackgroundColor(0x21, 0x42, 0x63, 0x84);

struct MetalImageUploadRectangle
{
    int x;
    int y;
    int width;
    int height;
};

MetalImageUploadRectangle GetMetalImageUploadRectangle(MetalImageUploadRegion region)
{
    switch (region)
    {
        case MetalImageUploadRegion::Full:
            return {0, 0, kMetalImageSize, kMetalImageSize};
        case MetalImageUploadRegion::Partial:
            // Rows of 3 pixels need padding for the default GL_UNPACK_ALIGNMENT of 4 with the 3 and
            // 2 byte pixel formats.
            return {1, 1, 3, 2};
    }
}

// The color that GL reads for a stored color: OpenGL ES 3.0 sections 3.9.2.1 (table 3.24) and
// 4.3.2 take a missing alpha component to be one.
GLColor MetalImageReadColor(GLenum sizedInternalFormat, GLColor color)
{
    if (!MetalImageHasAlpha(sizedInternalFormat))
    {
        color.A = 255;
    }
    return color;
}

// Makes a Metal texture that holds kMetalImageBackgroundColor when an image with the sized internal
// format interprets it.
ScopedMetalTextureRef CreateMetalImageTexture(EGLDisplay display,
                                              MetalImageTextureFormat textureFormat,
                                              GLenum sizedInternalFormat)
{
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MetalImagePixelFormat(textureFormat)
                                     width:kMetalImageSize
                                    height:kMetalImageSize
                                 mipmapped:NO];
    descriptor.usage                 = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite |
                                       MTLTextureUsageRenderTarget | MTLTextureUsagePixelFormatView;
    ScopedMetalTextureRef textureMtl([GetMtlDevice(display) newTextureWithDescriptor:descriptor]);
    if (!textureMtl)
    {
        return textureMtl;
    }
    const std::array<GLubyte, 4> backgroundBytes =
        MetalImageBytes(textureFormat, sizedInternalFormat, kMetalImageBackgroundColor);
    std::vector<GLubyte> backgroundData(kMetalImageSize * kMetalImageSize * 4);
    for (size_t i = 0; i < backgroundData.size(); ++i)
    {
        backgroundData[i] = backgroundBytes[i % 4];
    }
    [textureMtl replaceRegion:MTLRegionMake2D(0, 0, kMetalImageSize, kMetalImageSize)
                  mipmapLevel:0
                        slice:0
                    withBytes:backgroundData.data()
                  bytesPerRow:kMetalImageSize * 4
                bytesPerImage:backgroundData.size()];
    return textureMtl;
}

EGLImageKHR CreateMetalImage(EGLDisplay display,
                             id<MTLTexture> textureMtl,
                             MetalImageInternalFormat internalFormat)
{
    std::vector<EGLint> attribs;
    if (internalFormat != MetalImageInternalFormat::None)
    {
        attribs.push_back(EGL_TEXTURE_INTERNAL_FORMAT_ANGLE);
        attribs.push_back(static_cast<EGLint>(MetalImageInternalFormatEnum(internalFormat)));
    }
    attribs.push_back(EGL_NONE);
    return eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                             reinterpret_cast<EGLClientBuffer>(textureMtl), attribs.data());
}

void PrintMetalImageFormats(std::ostream &os,
                            MetalImageTextureFormat textureFormat,
                            MetalImageInternalFormat internalFormat)
{
    switch (textureFormat)
    {
        case MetalImageTextureFormat::RGBA8Unorm:
            os << "__RGBA8UnormMetalTexture";
            break;
        case MetalImageTextureFormat::BGRA8Unorm:
            os << "__BGRA8UnormMetalTexture";
            break;
        case MetalImageTextureFormat::RGBA8UnormSRGB:
            os << "__RGBA8UnormSRGBMetalTexture";
            break;
        case MetalImageTextureFormat::BGRA8UnormSRGB:
            os << "__BGRA8UnormSRGBMetalTexture";
            break;
    }
    switch (internalFormat)
    {
        case MetalImageInternalFormat::None:
            os << "_NoInternalFormat";
            break;
        case MetalImageInternalFormat::RGB:
            os << "_RGBImage";
            break;
        case MetalImageInternalFormat::RGBA:
            os << "_RGBAImage";
            break;
        case MetalImageInternalFormat::BGRA:
            os << "_BGRAImage";
            break;
        case MetalImageInternalFormat::RGB8:
            os << "_RGB8Image";
            break;
        case MetalImageInternalFormat::RGBA8:
            os << "_RGBA8Image";
            break;
        case MetalImageInternalFormat::BGRA8:
            os << "_BGRA8Image";
            break;
        case MetalImageInternalFormat::RGBX8:
            os << "_RGBX8Image";
            break;
        case MetalImageInternalFormat::SRGB:
            os << "_SRGBImage";
            break;
        case MetalImageInternalFormat::SRGBAlpha:
            os << "_SRGBAlphaImage";
            break;
        case MetalImageInternalFormat::SRGB8:
            os << "_SRGB8Image";
            break;
        case MetalImageInternalFormat::SRGB8Alpha8:
            os << "_SRGB8Alpha8Image";
            break;
    }
}

void PrintMetalImageRobustInit(std::ostream &os, MetalImageRobustInit robustInit)
{
    os << (robustInit == MetalImageRobustInit::Enabled ? "_RobustInit" : "_NoRobustInit");
}

auto MetalImageRobustInits()
{
    return testing::Values(MetalImageRobustInit::Disabled, MetalImageRobustInit::Enabled);
}

using ImageTestMetalTexSubImageParams = std::tuple<PlatformParameters,
                                                   MetalImageTextureFormat,
                                                   MetalImageInternalFormat,
                                                   MetalImageUploadFormat,
                                                   MetalImageUploadSource,
                                                   MetalImageUploadRegion,
                                                   MetalImageRobustInit>;

std::string ImageTestMetalTexSubImagePrint(
    const ::testing::TestParamInfo<ImageTestMetalTexSubImageParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param);
    PrintMetalImageFormats(ss, std::get<1>(info.param), std::get<2>(info.param));
    switch (std::get<3>(info.param))
    {
        case MetalImageUploadFormat::RGBUnsignedByte:
            ss << "_RGBUnsignedByte";
            break;
        case MetalImageUploadFormat::RGBAUnsignedByte:
            ss << "_RGBAUnsignedByte";
            break;
        case MetalImageUploadFormat::BGRAUnsignedByte:
            ss << "_BGRAUnsignedByte";
            break;
        case MetalImageUploadFormat::RGBUnsignedShort565:
            ss << "_RGBUnsignedShort565";
            break;
        case MetalImageUploadFormat::RGBAUnsignedShort4444:
            ss << "_RGBAUnsignedShort4444";
            break;
        case MetalImageUploadFormat::RGBAUnsignedShort5551:
            ss << "_RGBAUnsignedShort5551";
            break;
        case MetalImageUploadFormat::RGBUnsignedInt2101010Rev:
            ss << "_RGBUnsignedInt2101010Rev";
            break;
        case MetalImageUploadFormat::RGBHalfFloat:
            ss << "_RGBHalfFloat";
            break;
        case MetalImageUploadFormat::RGBFloat:
            ss << "_RGBFloat";
            break;
        case MetalImageUploadFormat::SRGBUnsignedByte:
            ss << "_SRGBUnsignedByte";
            break;
        case MetalImageUploadFormat::SRGBAlphaUnsignedByte:
            ss << "_SRGBAlphaUnsignedByte";
            break;
    }
    switch (std::get<4>(info.param))
    {
        case MetalImageUploadSource::ClientMemory:
            ss << "_ClientMemory";
            break;
        case MetalImageUploadSource::PixelUnpackBuffer:
            ss << "_PixelUnpackBuffer";
            break;
    }
    switch (std::get<5>(info.param))
    {
        case MetalImageUploadRegion::Full:
            ss << "_FullRegion";
            break;
        case MetalImageUploadRegion::Partial:
            ss << "_PartialRegion";
            break;
    }
    PrintMetalImageRobustInit(ss, std::get<6>(info.param));
    return ss.str();
}

class ImageTestMetalTexSubImage : public ANGLETest<ImageTestMetalTexSubImageParams>
{
  protected:
    ImageTestMetalTexSubImage()
    {
        setWindowWidth(kMetalImageSize);
        setWindowHeight(kMetalImageSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setRobustResourceInit(std::get<6>(GetParam()) == MetalImageRobustInit::Enabled);
    }
};

}  // anonymous namespace

// Tests that glTexSubImage2D into a target texture of an EGLImage of a Metal texture stores the
// uploaded R, G, B (and A) values in the channels of the Metal texture that the image's internal
// format defines, and generates GL_INVALID_OPERATION without modifying the texture if format and
// type are not valid for the internal format.
TEST_P(ImageTestMetalTexSubImage, TexSubImage)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled(kOESExt) ||
                       !IsEGLDisplayExtensionEnabled(display, kBaseExt));
    ANGLE_SKIP_TEST_IF(!HasImageNativeMetalTextureExt(display));

    const MetalImageTextureFormat textureFormat   = std::get<1>(GetParam());
    const MetalImageInternalFormat internalFormat = std::get<2>(GetParam());
    const MetalImageUploadFormat uploadFormat     = std::get<3>(GetParam());
    const MetalImageUploadSource uploadSource     = std::get<4>(GetParam());
    const MetalImageUploadRectangle region = GetMetalImageUploadRectangle(std::get<5>(GetParam()));
    const bool isES3                       = getClientMajorVersion() >= 3;
    const GLenum sizedInternalFormat = MetalImageSizedInternalFormat(textureFormat, internalFormat);

    ANGLE_SKIP_TEST_IF(sizedInternalFormat == GL_RGBX8_ANGLE &&
                       !IsGLExtensionEnabled("GL_ANGLE_rgbx_internal_format"));
    // Pixel unpack buffers need ES 3.0 or GL_NV_pixel_buffer_object.
    ANGLE_SKIP_TEST_IF(uploadSource == MetalImageUploadSource::PixelUnpackBuffer && !isES3 &&
                       !EnsureGLExtensionEnabled("GL_NV_pixel_buffer_object"));
    // The sRGB images and data formats need ES 3.0 or GL_EXT_sRGB, and the sRGB data formats need
    // GL_EXT_sRGB on ES 3.0 too.
    const bool isSRGBUpload = uploadFormat == MetalImageUploadFormat::SRGBUnsignedByte ||
                              uploadFormat == MetalImageUploadFormat::SRGBAlphaUnsignedByte;
    ANGLE_SKIP_TEST_IF(
        (isSRGBUpload || (IsMetalImageSRGB(textureFormat, internalFormat) && !isES3)) &&
        !EnsureGLExtensionEnabled("GL_EXT_sRGB"));
    // The types of ES 3.0 that ES 2.0 has with extensions, and GL_HALF_FLOAT_OES.
    ANGLE_SKIP_TEST_IF(uploadFormat == MetalImageUploadFormat::RGBUnsignedInt2101010Rev && !isES3 &&
                       !EnsureGLExtensionEnabled("GL_EXT_texture_type_2_10_10_10_REV"));
    ANGLE_SKIP_TEST_IF(uploadFormat == MetalImageUploadFormat::RGBHalfFloat &&
                       !EnsureGLExtensionEnabled("GL_OES_texture_half_float"));
    ANGLE_SKIP_TEST_IF(uploadFormat == MetalImageUploadFormat::RGBFloat && !isES3 &&
                       !EnsureGLExtensionEnabled("GL_OES_texture_float"));

    const bool isValid =
        IsMetalImageUploadValid(sizedInternalFormat, uploadFormat, isES3,
                                EnsureGLExtensionEnabled("GL_OES_required_internalformat"));

    // The Metal texture holds kMetalImageBackgroundColor. The image reinterprets it in another
    // pixel format if the internal format differs from the Metal texture's.
    ScopedMetalTextureRef textureMtl =
        CreateMetalImageTexture(display, textureFormat, sizedInternalFormat);
    ASSERT_TRUE(textureMtl.get() != nil);
    EGLImageKHR image = CreateMetalImage(display, textureMtl.get(), internalFormat);
    ASSERT_EGL_SUCCESS();
    ASSERT_NE(EGL_NO_IMAGE_KHR, image);

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
    ASSERT_GL_NO_ERROR();

    // Build the upload data with the default GL_UNPACK_ALIGNMENT of 4.
    const size_t pixelBytes = MetalImageUploadPixelBytes(uploadFormat);
    const size_t rowPitch   = rx::roundUpPow2<size_t>(pixelBytes * region.width, 4);
    std::vector<GLubyte> data(rowPitch * region.height, 0);
    std::vector<GLColor> regionColors(region.width * region.height);
    for (int y = 0; y < region.height; ++y)
    {
        for (int x = 0; x < region.width; ++x)
        {
            const int index     = y * region.width + x;
            const GLColor c     = MetalImageUploadColor(index);
            const size_t offset = y * rowPitch + x * pixelBytes;
            GLColor &expected   = regionColors[index];
            switch (uploadFormat)
            {
                case MetalImageUploadFormat::RGBUnsignedByte:
                case MetalImageUploadFormat::SRGBUnsignedByte:
                    data[offset + 0] = c.R;
                    data[offset + 1] = c.G;
                    data[offset + 2] = c.B;
                    expected         = GLColor(c.R, c.G, c.B, 255);
                    break;
                case MetalImageUploadFormat::RGBAUnsignedByte:
                case MetalImageUploadFormat::SRGBAlphaUnsignedByte:
                    data[offset + 0] = c.R;
                    data[offset + 1] = c.G;
                    data[offset + 2] = c.B;
                    data[offset + 3] = c.A;
                    expected         = c;
                    break;
                case MetalImageUploadFormat::BGRAUnsignedByte:
                    data[offset + 0] = c.B;
                    data[offset + 1] = c.G;
                    data[offset + 2] = c.R;
                    data[offset + 3] = c.A;
                    expected         = c;
                    break;
                case MetalImageUploadFormat::RGBUnsignedShort565:
                case MetalImageUploadFormat::RGBAUnsignedShort4444:
                case MetalImageUploadFormat::RGBAUnsignedShort5551:
                {
                    uint16_t value = 0;
                    if (uploadFormat == MetalImageUploadFormat::RGBUnsignedShort565)
                    {
                        const uint16_t r = (2 + index) & 0x1F;
                        const uint16_t g = (10 + 3 * index) & 0x3F;
                        const uint16_t b = (20 + index) & 0x1F;
                        value            = static_cast<uint16_t>((r << 11) | (g << 5) | b);
                        expected         = GLColor(MetalImageUnorm8FromUnorm(r, 5),
                                                   MetalImageUnorm8FromUnorm(g, 6),
                                                   MetalImageUnorm8FromUnorm(b, 5), 255);
                    }
                    else if (uploadFormat == MetalImageUploadFormat::RGBAUnsignedShort4444)
                    {
                        const uint16_t r = (1 + index) & 0xF;
                        const uint16_t g = (5 + index) & 0xF;
                        const uint16_t b = (9 + index) & 0xF;
                        const uint16_t a = (13 + index) & 0xF;
                        value    = static_cast<uint16_t>((r << 12) | (g << 8) | (b << 4) | a);
                        expected = GLColor(
                            MetalImageUnorm8FromUnorm(r, 4), MetalImageUnorm8FromUnorm(g, 4),
                            MetalImageUnorm8FromUnorm(b, 4), MetalImageUnorm8FromUnorm(a, 4));
                    }
                    else
                    {
                        const uint16_t r = (2 + index) & 0x1F;
                        const uint16_t g = (10 + index) & 0x1F;
                        const uint16_t b = (20 + index) & 0x1F;
                        const uint16_t a = index & 1;
                        value    = static_cast<uint16_t>((r << 11) | (g << 6) | (b << 1) | a);
                        expected = GLColor(
                            MetalImageUnorm8FromUnorm(r, 5), MetalImageUnorm8FromUnorm(g, 5),
                            MetalImageUnorm8FromUnorm(b, 5), MetalImageUnorm8FromUnorm(a, 1));
                    }
                    // The data is in the native byte order, little endian on Apple platforms.
                    data[offset + 0] = static_cast<GLubyte>(value & 0xFF);
                    data[offset + 1] = static_cast<GLubyte>(value >> 8);
                    break;
                }
                case MetalImageUploadFormat::RGBUnsignedInt2101010Rev:
                {
                    // 10-bit values that convert to the 8-bit values of the color, and a 2-bit
                    // alpha that GL_RGB data doesn't have.
                    const uint32_t value = (static_cast<uint32_t>(c.R) << 2) |
                                           (static_cast<uint32_t>(c.G) << 12) |
                                           (static_cast<uint32_t>(c.B) << 22) |
                                           (static_cast<uint32_t>(index & 3) << 30);
                    memcpy(&data[offset], &value, sizeof(value));
                    expected = GLColor(c.R, c.G, c.B, 255);
                    break;
                }
                case MetalImageUploadFormat::RGBHalfFloat:
                {
                    const GLhalf values[] = {gl::float32ToFloat16(c.R / 255.0f),
                                             gl::float32ToFloat16(c.G / 255.0f),
                                             gl::float32ToFloat16(c.B / 255.0f)};
                    memcpy(&data[offset], values, sizeof(values));
                    expected = GLColor(c.R, c.G, c.B, 255);
                    break;
                }
                case MetalImageUploadFormat::RGBFloat:
                {
                    const GLfloat values[] = {c.R / 255.0f, c.G / 255.0f, c.B / 255.0f};
                    memcpy(&data[offset], values, sizeof(values));
                    expected = GLColor(c.R, c.G, c.B, 255);
                    break;
                }
            }
            if (!MetalImageHasAlpha(sizedInternalFormat))
            {
                expected.A = 255;
            }
        }
    }

    GLBuffer unpackBuffer;
    const void *pixels = data.data();
    if (uploadSource == MetalImageUploadSource::PixelUnpackBuffer)
    {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
        glBufferData(GL_PIXEL_UNPACK_BUFFER, data.size(), data.data(), GL_STATIC_DRAW);
        pixels = nullptr;
    }
    glTexSubImage2D(GL_TEXTURE_2D, 0, region.x, region.y, region.width, region.height,
                    MetalImageUploadGLFormat(uploadFormat), MetalImageUploadGLType(uploadFormat),
                    pixels);
    if (isValid)
    {
        EXPECT_GL_NO_ERROR();
    }
    else
    {
        EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    }
    if (uploadSource == MetalImageUploadSource::PixelUnpackBuffer)
    {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    }

    // The expected contents: the uploaded colors inside the region if the upload is valid, the
    // background elsewhere. A texture without alpha reads alpha as 1.
    GLColor background = kMetalImageBackgroundColor;
    if (!MetalImageHasAlpha(sizedInternalFormat))
    {
        background.A = 255;
    }
    std::vector<GLColor> expected(kMetalImageSize * kMetalImageSize, background);
    if (isValid)
    {
        for (int y = 0; y < region.height; ++y)
        {
            for (int x = 0; x < region.width; ++x)
            {
                expected[(region.y + y) * kMetalImageSize + region.x + x] =
                    regionColors[y * region.width + x];
            }
        }
    }

    GLFramebuffer framebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    std::vector<GLColor> actual(kMetalImageSize * kMetalImageSize);
    glReadPixels(0, 0, kMetalImageSize, kMetalImageSize, GL_RGBA, GL_UNSIGNED_BYTE, actual.data());
    ASSERT_GL_NO_ERROR();
    for (int y = 0; y < kMetalImageSize; ++y)
    {
        for (int x = 0; x < kMetalImageSize; ++x)
        {
            EXPECT_EQ(expected[y * kMetalImageSize + x], actual[y * kMetalImageSize + x])
                << "GL readback of x: " << x << " y: " << y;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    // The alpha bytes of an image without alpha are not defined, so only the color bytes are
    // checked for it.
    glFinish();
    std::vector<GLubyte> bytes(kMetalImageSize * kMetalImageSize * 4);
    GetTextureSliceBytes(textureMtl.get(), kMetalImageSize * 4,
                         MTLRegionMake2D(0, 0, kMetalImageSize, kMetalImageSize), 0, 0, bytes);
    const size_t checkedBytes = MetalImageHasAlpha(sizedInternalFormat) ? 4 : 3;
    for (int y = 0; y < kMetalImageSize; ++y)
    {
        for (int x = 0; x < kMetalImageSize; ++x)
        {
            const size_t pixel = y * kMetalImageSize + x;
            const std::array<GLubyte, 4> expectedBytes =
                MetalImageBytes(textureFormat, sizedInternalFormat, expected[pixel]);
            const std::vector<GLubyte> expectedChecked(expectedBytes.begin(),
                                                       expectedBytes.begin() + checkedBytes);
            const std::vector<GLubyte> actualChecked(bytes.begin() + pixel * 4,
                                                     bytes.begin() + pixel * 4 + checkedBytes);
            EXPECT_EQ(expectedChecked, actualChecked)
                << "Metal texture bytes of x: " << x << " y: " << y;
        }
    }

    texture.reset();
    eglDestroyImageKHR(display, image);
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalTexSubImage);
ANGLE_INSTANTIATE_TEST_COMBINE_6(ImageTestMetalTexSubImage,
                                 ImageTestMetalTexSubImagePrint,
                                 testing::Values(MetalImageTextureFormat::RGBA8Unorm,
                                                 MetalImageTextureFormat::BGRA8Unorm,
                                                 MetalImageTextureFormat::RGBA8UnormSRGB,
                                                 MetalImageTextureFormat::BGRA8UnormSRGB),
                                 testing::Values(MetalImageInternalFormat::None,
                                                 MetalImageInternalFormat::RGB,
                                                 MetalImageInternalFormat::RGBA,
                                                 MetalImageInternalFormat::BGRA,
                                                 MetalImageInternalFormat::RGB8,
                                                 MetalImageInternalFormat::RGBA8,
                                                 MetalImageInternalFormat::BGRA8,
                                                 MetalImageInternalFormat::RGBX8,
                                                 MetalImageInternalFormat::SRGB,
                                                 MetalImageInternalFormat::SRGBAlpha,
                                                 MetalImageInternalFormat::SRGB8,
                                                 MetalImageInternalFormat::SRGB8Alpha8),
                                 testing::Values(MetalImageUploadFormat::RGBUnsignedByte,
                                                 MetalImageUploadFormat::RGBAUnsignedByte,
                                                 MetalImageUploadFormat::BGRAUnsignedByte,
                                                 MetalImageUploadFormat::RGBUnsignedShort565,
                                                 MetalImageUploadFormat::RGBAUnsignedShort4444,
                                                 MetalImageUploadFormat::RGBAUnsignedShort5551,
                                                 MetalImageUploadFormat::RGBUnsignedInt2101010Rev,
                                                 MetalImageUploadFormat::RGBHalfFloat,
                                                 MetalImageUploadFormat::RGBFloat,
                                                 MetalImageUploadFormat::SRGBUnsignedByte,
                                                 MetalImageUploadFormat::SRGBAlphaUnsignedByte),
                                 testing::Values(MetalImageUploadSource::ClientMemory,
                                                 MetalImageUploadSource::PixelUnpackBuffer),
                                 testing::Values(MetalImageUploadRegion::Full,
                                                 MetalImageUploadRegion::Partial),
                                 MetalImageRobustInits(),
                                 ES2_METAL(),
                                 ES3_METAL());

namespace
{
// The GL objects that are targets of the image.
enum class MetalImageTargets
{
    Texture,
    Renderbuffer,
    TwoTextures,
    TextureAndRenderbuffer,
};

// A color with distinct channels that differ from kMetalImageBackgroundColor.
const GLColor kMetalImageDrawColor(0x30, 0x60, 0x90, 0x40);

// The rectangle of the scissored draws and clears.
constexpr int kMetalImageScissorX      = 1;
constexpr int kMetalImageScissorY      = 1;
constexpr int kMetalImageScissorWidth  = 2;
constexpr int kMetalImageScissorHeight = 2;

void ExpectMetalImageColorsNear(const std::vector<GLColor> &expected,
                                const std::vector<GLColor> &actual,
                                int tolerance,
                                const char *what)
{
    ASSERT_EQ(expected.size(), actual.size());
    for (size_t i = 0; i < expected.size(); ++i)
    {
        const GLColor &e = expected[i];
        const GLColor &a = actual[i];
        EXPECT_TRUE(std::abs(e.R - a.R) <= tolerance && std::abs(e.G - a.G) <= tolerance &&
                    std::abs(e.B - a.B) <= tolerance && std::abs(e.A - a.A) <= tolerance)
            << what << " of x: " << i % kMetalImageSize << " y: " << i / kMetalImageSize
            << ": expected " << e << ", actual " << a;
    }
}

// Reads the color attachment of the framebuffer that is bound to GL_FRAMEBUFFER.
std::vector<GLColor> ReadMetalImageFramebuffer()
{
    std::vector<GLColor> actual(kMetalImageSize * kMetalImageSize);
    glReadPixels(0, 0, kMetalImageSize, kMetalImageSize, GL_RGBA, GL_UNSIGNED_BYTE, actual.data());
    return actual;
}

// The colors through GL after a scissored draw or clear of color into the image.
std::vector<GLColor> ExpectedMetalImageColorsAfterScissoredWrite(GLenum sizedInternalFormat,
                                                                 const GLColor &color)
{
    std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat, kMetalImageBackgroundColor));
    for (int y = kMetalImageScissorY; y < kMetalImageScissorY + kMetalImageScissorHeight; ++y)
    {
        for (int x = kMetalImageScissorX; x < kMetalImageScissorX + kMetalImageScissorWidth; ++x)
        {
            expected[y * kMetalImageSize + x] = MetalImageReadColor(sizedInternalFormat, color);
        }
    }
    return expected;
}

// Expects the bytes of the Metal texture to hold the colors for an image of the Metal texture with
// the sized internal format.
void ExpectMetalImageTextureBytes(id<MTLTexture> textureMtl,
                                  MetalImageTextureFormat textureFormat,
                                  GLenum sizedInternalFormat,
                                  const std::vector<GLColor> &expected,
                                  int tolerance)
{
    std::vector<GLubyte> bytes(kMetalImageSize * kMetalImageSize * 4);
    GetTextureSliceBytes(textureMtl, kMetalImageSize * 4,
                         MTLRegionMake2D(0, 0, kMetalImageSize, kMetalImageSize), 0, 0, bytes);
    std::vector<GLColor> actual(kMetalImageSize * kMetalImageSize);
    std::vector<GLColor> expectedBytes(kMetalImageSize * kMetalImageSize);
    for (size_t i = 0; i < actual.size(); ++i)
    {
        const std::array<GLubyte, 4> e =
            MetalImageBytes(textureFormat, sizedInternalFormat, expected[i]);
        expectedBytes[i]               = GLColor(e[0], e[1], e[2], e[3]);
        actual[i] = GLColor(bytes[i * 4 + 0], bytes[i * 4 + 1], bytes[i * 4 + 2], bytes[i * 4 + 3]);
    }
    ExpectMetalImageColorsNear(expectedBytes, actual, tolerance, "Metal texture bytes");
}

using ImageTestMetalTargetsParams = std::tuple<PlatformParameters,
                                               MetalImageTextureFormat,
                                               MetalImageInternalFormat,
                                               MetalImageTargets,
                                               MetalImageRobustInit>;

std::string ImageTestMetalTargetsPrint(
    const ::testing::TestParamInfo<ImageTestMetalTargetsParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param);
    PrintMetalImageFormats(ss, std::get<1>(info.param), std::get<2>(info.param));
    switch (std::get<3>(info.param))
    {
        case MetalImageTargets::Texture:
            ss << "_Texture";
            break;
        case MetalImageTargets::Renderbuffer:
            ss << "_Renderbuffer";
            break;
        case MetalImageTargets::TwoTextures:
            ss << "_TwoTextures";
            break;
        case MetalImageTargets::TextureAndRenderbuffer:
            ss << "_TextureAndRenderbuffer";
            break;
    }
    PrintMetalImageRobustInit(ss, std::get<4>(info.param));
    return ss.str();
}

// Binds an EGLImage of a Metal texture that holds kMetalImageBackgroundColor to one or two GL
// targets, each attached to a framebuffer of its own.
class ImageTestMetalTargets : public ANGLETest<ImageTestMetalTargetsParams>
{
  protected:
    ImageTestMetalTargets()
    {
        setWindowWidth(kMetalImageSize);
        setWindowHeight(kMetalImageSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setRobustResourceInit(std::get<4>(GetParam()) == MetalImageRobustInit::Enabled);
    }

    MetalImageTextureFormat textureFormat() const { return std::get<1>(GetParam()); }
    MetalImageInternalFormat internalFormat() const { return std::get<2>(GetParam()); }
    MetalImageTargets targets() const { return std::get<3>(GetParam()); }
    GLenum sizedInternalFormat() const
    {
        return MetalImageSizedInternalFormat(textureFormat(), internalFormat());
    }

    bool isSupported() const
    {
        EGLDisplay display = getEGLWindow()->getDisplay();
        if (!IsGLExtensionEnabled(kOESExt) || !IsEGLDisplayExtensionEnabled(display, kBaseExt) ||
            !HasImageNativeMetalTextureExt(display))
        {
            return false;
        }
        if (IsMetalImageSRGB(textureFormat(), internalFormat()))
        {
            return false;
        }
        return sizedInternalFormat() != GL_RGBX8_ANGLE ||
               IsGLExtensionEnabled("GL_ANGLE_rgbx_internal_format");
    }

    void bindImageTargets()
    {
        EGLDisplay display = getEGLWindow()->getDisplay();
        mTextureMtl = CreateMetalImageTexture(display, textureFormat(), sizedInternalFormat());
        ASSERT_TRUE(mTextureMtl.get() != nil);
        mImage = CreateMetalImage(display, mTextureMtl.get(), internalFormat());
        ASSERT_EGL_SUCCESS();
        ASSERT_NE(EGL_NO_IMAGE_KHR, mImage);

        switch (targets())
        {
            case MetalImageTargets::Texture:
                mTargetIsTexture = {true};
                break;
            case MetalImageTargets::Renderbuffer:
                mTargetIsTexture = {false};
                break;
            case MetalImageTargets::TwoTextures:
                mTargetIsTexture = {true, true};
                break;
            case MetalImageTargets::TextureAndRenderbuffer:
                mTargetIsTexture = {true, false};
                break;
        }
        for (size_t i = 0; i < mTargetIsTexture.size(); ++i)
        {
            if (mTargetIsTexture[i])
            {
                glBindTexture(GL_TEXTURE_2D, mTextures[i]);
                glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, mImage);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            }
            else
            {
                glBindRenderbuffer(GL_RENDERBUFFER, mRenderbuffers[i]);
                glEGLImageTargetRenderbufferStorageOES(GL_RENDERBUFFER, mImage);
            }
            ASSERT_GL_NO_ERROR();
            glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffers[i]);
            if (mTargetIsTexture[i])
            {
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                       mTextures[i], 0);
            }
            else
            {
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                          mRenderbuffers[i]);
            }
            ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
        glViewport(0, 0, kMetalImageSize, kMetalImageSize);
    }

    // Expects each target to read the colors through GL, and the Metal texture to hold them.
    void expectImageColors(const std::vector<GLColor> &expected, int tolerance)
    {
        for (size_t i = 0; i < mTargetIsTexture.size(); ++i)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffers[i]);
            const std::vector<GLColor> actual = ReadMetalImageFramebuffer();
            ASSERT_GL_NO_ERROR();
            const std::string what = "GL readback of target " + std::to_string(i);
            ExpectMetalImageColorsNear(expected, actual, tolerance, what.c_str());
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glFinish();
        ExpectMetalImageTextureBytes(mTextureMtl.get(), textureFormat(), sizedInternalFormat(),
                                     expected, tolerance);
    }

    void testTearDown() override
    {
        for (size_t i = 0; i < mFramebuffers.size(); ++i)
        {
            mFramebuffers[i].reset();
            mTextures[i].reset();
            mRenderbuffers[i].reset();
        }
        if (mImage != EGL_NO_IMAGE_KHR)
        {
            eglDestroyImageKHR(getEGLWindow()->getDisplay(), mImage);
        }
    }

    ScopedMetalTextureRef mTextureMtl;
    EGLImageKHR mImage = EGL_NO_IMAGE_KHR;
    std::vector<bool> mTargetIsTexture;
    std::array<GLTexture, 2> mTextures;
    std::array<GLRenderbuffer, 2> mRenderbuffers;
    std::array<GLFramebuffer, 2> mFramebuffers;
};

// The same, for the tests that sample the image, which need a texture target.
class ImageTestMetalTextureTargets : public ImageTestMetalTargets
{};

// The same, for the tests that blit from the image, which need OpenGL ES 3.0.
class ImageTestMetalBlitTargets : public ImageTestMetalTargets
{};

// The same, for the tests that need robust resource initialization.
class ImageTestMetalRobustInitTargets : public ImageTestMetalTargets
{};

}  // anonymous namespace

// Tests that the targets of an image read the image's colors through GL without writes, and that
// the bytes of the Metal texture keep their colors. An image without alpha reads alpha as one.
TEST_P(ImageTestMetalTargets, ReadPixels)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    const std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageBackgroundColor));
    expectImageColors(expected, 0);
}

// Tests that a scissored draw into an image writes the drawn colors, and keeps an alpha of one in
// an image without alpha, inside and outside of the scissor.
TEST_P(ImageTestMetalTargets, ScissoredDraw)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    glUseProgram(program);
    const GLint colorLocation = glGetUniformLocation(program, essl1_shaders::ColorUniform());
    ASSERT_NE(-1, colorLocation);
    glUniform4fv(colorLocation, 1, kMetalImageDrawColor.toNormalizedVector().data());

    glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffers[0]);
    glEnable(GL_SCISSOR_TEST);
    glScissor(kMetalImageScissorX, kMetalImageScissorY, kMetalImageScissorWidth,
              kMetalImageScissorHeight);
    drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
    glDisable(GL_SCISSOR_TEST);
    ASSERT_GL_NO_ERROR();

    expectImageColors(
        ExpectedMetalImageColorsAfterScissoredWrite(sizedInternalFormat(), kMetalImageDrawColor),
        1);
}

// Tests that a scissored clear of an image writes the clear color, and keeps an alpha of one in an
// image without alpha, inside and outside of the scissor.
TEST_P(ImageTestMetalTargets, ScissoredClear)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffers[0]);
    const Vector4 clearColor = kMetalImageDrawColor.toNormalizedVector();
    glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
    glEnable(GL_SCISSOR_TEST);
    glScissor(kMetalImageScissorX, kMetalImageScissorY, kMetalImageScissorWidth,
              kMetalImageScissorHeight);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    ASSERT_GL_NO_ERROR();

    expectImageColors(
        ExpectedMetalImageColorsAfterScissoredWrite(sizedInternalFormat(), kMetalImageDrawColor),
        1);
}

// Tests that glCopyTexSubImage2D from an image into a texture of the same base format copies the
// colors that GL reads from the image: OpenGL ES 3.0 section 3.8.5 converts the read color buffer
// as glReadPixels does, which takes a missing alpha to be one.
TEST_P(ImageTestMetalTargets, CopyTexSubImage)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    // OpenGL ES 3.0 section 3.8.5: the base internal format of the destination can't have
    // components that the source doesn't have, so an image without alpha is copied to RGB.
    GLenum destinationFormat = GL_RGB;
    if (MetalImageHasAlpha(sizedInternalFormat()))
    {
        destinationFormat = sizedInternalFormat() == GL_BGRA8_EXT ? GL_BGRA_EXT : GL_RGBA;
    }
    const std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageBackgroundColor));

    for (size_t i = 0; i < mTargetIsTexture.size(); ++i)
    {
        GLTexture destination;
        glBindTexture(GL_TEXTURE_2D, destination);
        glTexImage2D(GL_TEXTURE_2D, 0, destinationFormat, kMetalImageSize, kMetalImageSize, 0,
                     destinationFormat, GL_UNSIGNED_BYTE, nullptr);
        glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffers[i]);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, kMetalImageSize, kMetalImageSize);
        ASSERT_GL_NO_ERROR();

        GLFramebuffer destinationFramebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, destinationFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        const std::vector<GLColor> actual = ReadMetalImageFramebuffer();
        ASSERT_GL_NO_ERROR();
        const std::string what = "Copy from target " + std::to_string(i);
        ExpectMetalImageColorsNear(expected, actual, 0, what.c_str());
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    expectImageColors(expected, 0);
}

// Tests that sampling the texture targets of an image returns its colors, with an alpha of one
// for an image without alpha: OpenGL ES 3.0 section 3.9.2.1, table 3.24.
TEST_P(ImageTestMetalTextureTargets, Sample)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Texture2D(), essl1_shaders::fs::Texture2D());
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, essl1_shaders::Texture2DUniform()), 0);
    const std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageBackgroundColor));

    for (size_t i = 0; i < mTargetIsTexture.size(); ++i)
    {
        if (!mTargetIsTexture[i])
        {
            continue;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        glBindTexture(GL_TEXTURE_2D, mTextures[i]);
        drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
        const std::vector<GLColor> actual = ReadMetalImageFramebuffer();
        ASSERT_GL_NO_ERROR();
        const std::string what = "Sampling of target " + std::to_string(i);
        ExpectMetalImageColorsNear(expected, actual, 0, what.c_str());
    }

    expectImageColors(expected, 0);
}

// Tests that glBlitFramebuffer from an image to an RGBA8 renderbuffer writes the colors that GL
// reads from the image: OpenGL ES 3.0 section 4.3.3 reads the source as glReadPixels does, which
// takes a missing alpha to be one.
TEST_P(ImageTestMetalBlitTargets, BlitFramebuffer)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    const std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageBackgroundColor));

    for (size_t i = 0; i < mTargetIsTexture.size(); ++i)
    {
        GLRenderbuffer destination;
        glBindRenderbuffer(GL_RENDERBUFFER, destination);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kMetalImageSize, kMetalImageSize);
        GLFramebuffer destinationFramebuffer;
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, destinationFramebuffer);
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                  destination);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_DRAW_FRAMEBUFFER);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, mFramebuffers[i]);
        glBlitFramebuffer(0, 0, kMetalImageSize, kMetalImageSize, 0, 0, kMetalImageSize,
                          kMetalImageSize, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        ASSERT_GL_NO_ERROR();

        glBindFramebuffer(GL_FRAMEBUFFER, destinationFramebuffer);
        const std::vector<GLColor> actual = ReadMetalImageFramebuffer();
        ASSERT_GL_NO_ERROR();
        const std::string what = "Blit from target " + std::to_string(i);
        ExpectMetalImageColorsNear(expected, actual, 0, what.c_str());
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    expectImageColors(expected, 0);
}

// Tests that glBlitFramebuffer from an RGBA8 renderbuffer to all of an image writes the colors of
// the renderbuffer, and keeps an alpha of one in an image without alpha.
TEST_P(ImageTestMetalBlitTargets, BlitFramebufferInto)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    GLRenderbuffer source;
    glBindRenderbuffer(GL_RENDERBUFFER, source);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kMetalImageSize, kMetalImageSize);
    GLFramebuffer sourceFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, sourceFramebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, source);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    const Vector4 drawColor = kMetalImageDrawColor.toNormalizedVector();
    glClearColor(drawColor[0], drawColor[1], drawColor[2], drawColor[3]);
    glClear(GL_COLOR_BUFFER_BIT);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, mFramebuffers[0]);
    glBlitFramebuffer(0, 0, kMetalImageSize, kMetalImageSize, 0, 0, kMetalImageSize,
                      kMetalImageSize, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    const std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageDrawColor));
    expectImageColors(expected, 1);
}

// Tests that glCopyTexSubImage2D from an RGBA8 renderbuffer into a part of the texture target of
// an image writes the colors of the renderbuffer there, and keeps an alpha of one in an image
// without alpha: OpenGL ES 3.0 section 3.8.5 converts the read colors to the internal format of the
// texture.
TEST_P(ImageTestMetalTextureTargets, CopyTexSubImageInto)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 &&
                       !EnsureGLExtensionEnabled("GL_OES_rgb8_rgba8"));
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    GLRenderbuffer source;
    glBindRenderbuffer(GL_RENDERBUFFER, source);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kMetalImageSize, kMetalImageSize);
    GLFramebuffer sourceFramebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, sourceFramebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, source);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    const Vector4 drawColor = kMetalImageDrawColor.toNormalizedVector();
    glClearColor(drawColor[0], drawColor[1], drawColor[2], drawColor[3]);
    glClear(GL_COLOR_BUFFER_BIT);

    glBindTexture(GL_TEXTURE_2D, mTextures[0]);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, kMetalImageScissorX, kMetalImageScissorY, 0, 0,
                        kMetalImageScissorWidth, kMetalImageScissorHeight);
    ASSERT_GL_NO_ERROR();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    expectImageColors(
        ExpectedMetalImageColorsAfterScissoredWrite(sizedInternalFormat(), kMetalImageDrawColor),
        1);
}

// Tests that glCopySubTextureCHROMIUM from the texture targets of an image into an RGBA8 texture
// copies the colors that sampling the image returns, with an alpha of one for an image without
// alpha.
TEST_P(ImageTestMetalTextureTargets, CopySubTextureFrom)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_CHROMIUM_copy_texture"));
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    const std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageBackgroundColor));

    for (size_t i = 0; i < mTargetIsTexture.size(); ++i)
    {
        if (!mTargetIsTexture[i])
        {
            continue;
        }
        GLTexture destination;
        glBindTexture(GL_TEXTURE_2D, destination);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kMetalImageSize, kMetalImageSize, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, nullptr);
        glCopySubTextureCHROMIUM(mTextures[i], 0, GL_TEXTURE_2D, destination, 0, 0, 0, 0, 0,
                                 kMetalImageSize, kMetalImageSize, GL_FALSE, GL_FALSE, GL_FALSE);
        ASSERT_GL_NO_ERROR();

        GLFramebuffer destinationFramebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, destinationFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        const std::vector<GLColor> actual = ReadMetalImageFramebuffer();
        ASSERT_GL_NO_ERROR();
        const std::string what = "Copy from target " + std::to_string(i);
        ExpectMetalImageColorsNear(expected, actual, 0, what.c_str());
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    expectImageColors(expected, 0);
}

// Tests that glCopySubTextureCHROMIUM from an RGBA8 texture into a part of the texture target of an
// image writes the colors of the texture there, and keeps an alpha of one in an image without
// alpha.
TEST_P(ImageTestMetalTextureTargets, CopySubTextureInto)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ANGLE_SKIP_TEST_IF(!EnsureGLExtensionEnabled("GL_CHROMIUM_copy_texture"));
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    GLTexture source;
    glBindTexture(GL_TEXTURE_2D, source);
    const std::vector<GLColor> sourceColors(kMetalImageSize * kMetalImageSize,
                                            kMetalImageDrawColor);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kMetalImageSize, kMetalImageSize, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, sourceColors.data());
    glCopySubTextureCHROMIUM(source, 0, GL_TEXTURE_2D, mTextures[0], 0, kMetalImageScissorX,
                             kMetalImageScissorY, 0, 0, kMetalImageScissorWidth,
                             kMetalImageScissorHeight, GL_FALSE, GL_FALSE, GL_FALSE);
    ASSERT_GL_NO_ERROR();

    expectImageColors(
        ExpectedMetalImageColorsAfterScissoredWrite(sizedInternalFormat(), kMetalImageDrawColor),
        1);
}

// Tests that glGenerateMipmap of a texture target of an image, which makes the texture stop using
// the image as its levels are not complete (EGL_KHR_image_base), keeps the colors of the image in
// level 0, generates the smaller levels from them, and leaves the colors of the image, with an
// alpha of one in an image without alpha.
TEST_P(ImageTestMetalTextureTargets, GenerateMipmap)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    glBindTexture(GL_TEXTURE_2D, mTextures[0]);
    glGenerateMipmap(GL_TEXTURE_2D);
    ASSERT_GL_NO_ERROR();

    const GLColor expectedColor =
        MetalImageReadColor(sizedInternalFormat(), kMetalImageBackgroundColor);
    // Attaching levels other than 0 needs OpenGL ES 3.0 or GL_OES_fbo_render_mipmap.
    const bool canAttachLevels =
        getClientMajorVersion() >= 3 || EnsureGLExtensionEnabled("GL_OES_fbo_render_mipmap");
    const int levelCount = canAttachLevels ? 3 : 1;
    for (int level = 0; level < levelCount; ++level)
    {
        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mTextures[0],
                               level);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        const int levelSize = kMetalImageSize >> level;
        std::vector<GLColor> actual(levelSize * levelSize);
        glReadPixels(0, 0, levelSize, levelSize, GL_RGBA, GL_UNSIGNED_BYTE, actual.data());
        ASSERT_GL_NO_ERROR();
        for (int i = 0; i < levelSize * levelSize; ++i)
        {
            EXPECT_EQ(expectedColor, actual[i])
                << "GL readback of level " << level << " x: " << i % levelSize
                << " y: " << i / levelSize;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    glFinish();
    const std::vector<GLColor> expected(kMetalImageSize * kMetalImageSize, expectedColor);
    ExpectMetalImageTextureBytes(mTextureMtl.get(), textureFormat(), sizedInternalFormat(),
                                 expected, 0);
}

// Tests that a clear of all of an image writes the clear color, and an alpha of one in an image
// without alpha.
TEST_P(ImageTestMetalTargets, Clear)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffers[0]);
    const Vector4 clearColor = kMetalImageDrawColor.toNormalizedVector();
    glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
    glClear(GL_COLOR_BUFFER_BIT);
    ASSERT_GL_NO_ERROR();

    const std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageDrawColor));
    expectImageColors(expected, 1);
}

// Tests that a texture that is bound to an image after a clear of all of the image through another
// target reads the clear color, with an alpha of one in an image without alpha.
TEST_P(ImageTestMetalTargets, ClearThenBindAnotherTarget)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffers[0]);
    const Vector4 clearColor = kMetalImageDrawColor.toNormalizedVector();
    glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
    glClear(GL_COLOR_BUFFER_BIT);
    ASSERT_GL_NO_ERROR();

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, mImage);
    ASSERT_GL_NO_ERROR();
    GLFramebuffer framebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    const std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageDrawColor));
    ExpectMetalImageColorsNear(expected, ReadMetalImageFramebuffer(), 1,
                               "GL readback of the texture bound after the clear");
    ASSERT_GL_NO_ERROR();

    expectImageColors(expected, 1);
}

// Tests that targets that stop using an image without a use through GL leave the colors of the
// Metal texture, with an alpha of one in an image without alpha.
TEST_P(ImageTestMetalTargets, DeleteTargetsWithoutUse)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    for (size_t i = 0; i < mFramebuffers.size(); ++i)
    {
        mFramebuffers[i].reset();
        mTextures[i].reset();
        mRenderbuffers[i].reset();
    }
    ASSERT_GL_NO_ERROR();
    glFinish();

    const std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageBackgroundColor));
    ExpectMetalImageTextureBytes(mTextureMtl.get(), textureFormat(), sizedInternalFormat(),
                                 expected, 0);
}

// Tests that the next use of a target of an image after an invalidate with nothing written before
// initializes the image: robust resource initialization initializes the invalidated contents, which
// OpenGL ES 3.0 section 4.5 leaves undefined, to zero, with an alpha of one in an image without
// alpha.
TEST_P(ImageTestMetalRobustInitTargets, InvalidateThenReadPixels)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 &&
                       !EnsureGLExtensionEnabled("GL_EXT_discard_framebuffer"));
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffers[0]);
    const GLenum attachment = GL_COLOR_ATTACHMENT0;
    if (getClientMajorVersion() >= 3)
    {
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &attachment);
    }
    else
    {
        glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &attachment);
    }
    ASSERT_GL_NO_ERROR();

    const std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), GLColor::transparentBlack));
    expectImageColors(expected, 0);
}

// Tests that a texture target of an image that glGenerateMipmap made stop using the image
// (EGL_KHR_image_base), of an image that is then destroyed, is initialized and drawn to after an
// invalidate: the texture doesn't keep using the source of the image for the initialization of its
// emulated alpha. Robust resource initialization initializes the invalidated contents to zero, with
// an alpha of one in an image without alpha. The Metal texture keeps the colors of the image.
TEST_P(ImageTestMetalRobustInitTargets, GenerateMipmapThenDestroyImageThenInvalidate)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    // The test needs a texture target. Targets::Renderbuffer has none.
    ANGLE_SKIP_TEST_IF(targets() == MetalImageTargets::Renderbuffer);
    ANGLE_SKIP_TEST_IF(getClientMajorVersion() < 3 &&
                       !EnsureGLExtensionEnabled("GL_EXT_discard_framebuffer"));
    ASSERT_NO_FATAL_FAILURE(bindImageTargets());

    glBindTexture(GL_TEXTURE_2D, mTextures[0]);
    glGenerateMipmap(GL_TEXTURE_2D);
    ASSERT_GL_NO_ERROR();
    eglDestroyImageKHR(getEGLWindow()->getDisplay(), mImage);
    mImage = EGL_NO_IMAGE_KHR;
    ASSERT_EGL_SUCCESS();

    glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffers[0]);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    const GLenum attachment = GL_COLOR_ATTACHMENT0;
    auto invalidate         = [&]() {
        if (getClientMajorVersion() >= 3)
        {
            glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &attachment);
        }
        else
        {
            glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &attachment);
        }
    };
    invalidate();
    ASSERT_GL_NO_ERROR();
    const std::vector<GLColor> expectedInitialized(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), GLColor::transparentBlack));
    ExpectMetalImageColorsNear(expectedInitialized, ReadMetalImageFramebuffer(), 0,
                               "GL readback after the invalidate");
    ASSERT_GL_NO_ERROR();

    invalidate();
    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    glUseProgram(program);
    const Vector4 drawColor = kMetalImageDrawColor.toNormalizedVector();
    glUniform4f(glGetUniformLocation(program, essl1_shaders::ColorUniform()), drawColor[0],
                drawColor[1], drawColor[2], drawColor[3]);
    drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
    ASSERT_GL_NO_ERROR();
    const std::vector<GLColor> expectedDrawn(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageDrawColor));
    ExpectMetalImageColorsNear(expectedDrawn, ReadMetalImageFramebuffer(), 1,
                               "GL readback after the draw");
    ASSERT_GL_NO_ERROR();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    glFinish();
    const std::vector<GLColor> expected(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageBackgroundColor));
    ExpectMetalImageTextureBytes(mTextureMtl.get(), textureFormat(), sizedInternalFormat(),
                                 expected, 0);
}

namespace
{
// The usages of a Metal texture without MTLTextureUsageRenderTarget. MTLTextureUsageUnknown is not
// one of them: Metal gives such a texture every usage.
constexpr MTLTextureUsage kMetalImageNonRenderTargetUsages[] = {
    MTLTextureUsageShaderRead,
    MTLTextureUsageShaderWrite,
    MTLTextureUsagePixelFormatView,
    MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite,
    MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView,
    MTLTextureUsageShaderWrite | MTLTextureUsagePixelFormatView,
    MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite | MTLTextureUsagePixelFormatView,
};

using ImageTestMetalNonRenderTargetParams = std::
    tuple<PlatformParameters, MetalImageTextureFormat, MetalImageInternalFormat, MTLTextureUsage>;

std::string ImageTestMetalNonRenderTargetPrint(
    const ::testing::TestParamInfo<ImageTestMetalNonRenderTargetParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param);
    PrintMetalImageFormats(ss, std::get<1>(info.param), std::get<2>(info.param));
    const MTLTextureUsage usage = std::get<3>(info.param);
    ss << "_Usage";
    if (usage & MTLTextureUsageShaderRead)
    {
        ss << "ShaderRead";
    }
    if (usage & MTLTextureUsageShaderWrite)
    {
        ss << "ShaderWrite";
    }
    if (usage & MTLTextureUsagePixelFormatView)
    {
        ss << "PixelFormatView";
    }
    return ss.str();
}

class ImageTestMetalNonRenderTarget : public ANGLETest<ImageTestMetalNonRenderTargetParams>
{
  protected:
    ImageTestMetalNonRenderTarget()
    {
        setWindowWidth(kMetalImageSize);
        setWindowHeight(kMetalImageSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }
};
}  // anonymous namespace

// Tests that eglCreateImageKHR of a Metal texture without MTLTextureUsageRenderTarget generates
// EGL_BAD_PARAMETER, whatever the internal format of the image
// (EGL_ANGLE_metal_texture_client_buffer).
TEST_P(ImageTestMetalNonRenderTarget, CreateImageFails)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ANGLE_SKIP_TEST_IF(!IsEGLDisplayExtensionEnabled(display, kBaseExt));
    ANGLE_SKIP_TEST_IF(!HasImageNativeMetalTextureExt(display));

    const MetalImageTextureFormat textureFormat   = std::get<1>(GetParam());
    const MetalImageInternalFormat internalFormat = std::get<2>(GetParam());

    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MetalImagePixelFormat(textureFormat)
                                     width:kMetalImageSize
                                    height:kMetalImageSize
                                 mipmapped:NO];
    descriptor.usage                 = std::get<3>(GetParam());
    ScopedMetalTextureRef textureMtl([GetMtlDevice(display) newTextureWithDescriptor:descriptor]);
    ASSERT_TRUE(textureMtl.get() != nil);
    ASSERT_EQ(0u, textureMtl.get().usage & MTLTextureUsageRenderTarget);

    EGLImageKHR image = CreateMetalImage(display, textureMtl.get(), internalFormat);
    EXPECT_EQ(EGL_NO_IMAGE_KHR, image);
    EXPECT_EGL_ERROR(EGL_BAD_PARAMETER);
    if (image != EGL_NO_IMAGE_KHR)
    {
        eglDestroyImageKHR(display, image);
    }
}

namespace
{
using ImageTestMetalUnusedParams = std::tuple<PlatformParameters,
                                              MetalImageTextureFormat,
                                              MetalImageInternalFormat,
                                              MetalImageRobustInit>;

std::string ImageTestMetalUnusedPrint(
    const ::testing::TestParamInfo<ImageTestMetalUnusedParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param);
    PrintMetalImageFormats(ss, std::get<1>(info.param), std::get<2>(info.param));
    PrintMetalImageRobustInit(ss, std::get<3>(info.param));
    return ss.str();
}

class ImageTestMetalUnused : public ANGLETest<ImageTestMetalUnusedParams>
{
  protected:
    ImageTestMetalUnused()
    {
        setWindowWidth(kMetalImageSize);
        setWindowHeight(kMetalImageSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setRobustResourceInit(std::get<3>(GetParam()) == MetalImageRobustInit::Enabled);
    }
};
}  // anonymous namespace

// Tests that an image that GL doesn't use leaves all of the bytes of the Metal texture as they
// are, including the alpha of an image without alpha, while the image exists and after it is
// destroyed.
TEST_P(ImageTestMetalUnused, KeepsMetalTextureBytes)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled(kOESExt) ||
                       !IsEGLDisplayExtensionEnabled(display, kBaseExt));
    ANGLE_SKIP_TEST_IF(!HasImageNativeMetalTextureExt(display));

    const MetalImageTextureFormat textureFormat   = std::get<1>(GetParam());
    const MetalImageInternalFormat internalFormat = std::get<2>(GetParam());
    const GLenum sizedInternalFormat = MetalImageSizedInternalFormat(textureFormat, internalFormat);
    ANGLE_SKIP_TEST_IF(sizedInternalFormat == GL_RGBX8_ANGLE &&
                       !IsGLExtensionEnabled("GL_ANGLE_rgbx_internal_format"));

    ScopedMetalTextureRef textureMtl =
        CreateMetalImageTexture(display, textureFormat, sizedInternalFormat);
    ASSERT_TRUE(textureMtl.get() != nil);
    EGLImageKHR image = CreateMetalImage(display, textureMtl.get(), internalFormat);
    ASSERT_EGL_SUCCESS();
    ASSERT_NE(EGL_NO_IMAGE_KHR, image);

    // GL work that doesn't use the image.
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();
    ASSERT_GL_NO_ERROR();

    const std::vector<GLColor> expected(kMetalImageSize * kMetalImageSize,
                                        kMetalImageBackgroundColor);
    ExpectMetalImageTextureBytes(textureMtl.get(), textureFormat, sizedInternalFormat, expected, 0);

    eglDestroyImageKHR(display, image);
    ASSERT_EGL_SUCCESS();
    glFinish();
    ExpectMetalImageTextureBytes(textureMtl.get(), textureFormat, sizedInternalFormat, expected, 0);
}

namespace
{
class ImageTestMetalMipmapped : public ImageTestMetalUnused
{};

// Whether glGenerateMipmap accepts a texture of the sized internal format.
bool IsMetalImageGenerateMipmapValid(GLenum sizedInternalFormat, bool isES3)
{
    switch (sizedInternalFormat)
    {
        case GL_SRGB8:
            return false;
        case GL_SRGB8_ALPHA8:
        case GL_BGRA8_SRGB_ANGLEX:
            return isES3;
        default:
            return true;
    }
}
}  // anonymous namespace

// Tests that glGenerateMipmap of a texture target of an image of a Metal texture with mipmap levels
// generates the levels of the texture from the image, and leaves the levels of the Metal texture
// other than level 0, which are not part of the image: the target stops using the image
// (EGL_KHR_image_base) as its levels are not complete.
TEST_P(ImageTestMetalMipmapped, GenerateMipmapKeepsMetalTextureLevels)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled(kOESExt) ||
                       !IsEGLDisplayExtensionEnabled(display, kBaseExt));
    ANGLE_SKIP_TEST_IF(!HasImageNativeMetalTextureExt(display));

    const bool isES3                              = getClientMajorVersion() >= 3;
    const MetalImageTextureFormat textureFormat   = std::get<1>(GetParam());
    const MetalImageInternalFormat internalFormat = std::get<2>(GetParam());
    const GLenum sizedInternalFormat = MetalImageSizedInternalFormat(textureFormat, internalFormat);
    ANGLE_SKIP_TEST_IF(sizedInternalFormat == GL_RGBX8_ANGLE &&
                       !IsGLExtensionEnabled("GL_ANGLE_rgbx_internal_format"));
    ANGLE_SKIP_TEST_IF(IsMetalImageSRGB(textureFormat, internalFormat) && !isES3 &&
                       !EnsureGLExtensionEnabled("GL_EXT_sRGB"));

    // Level 0 holds kMetalImageBackgroundColor for the image, the other levels a color of their
    // own. The usage has no MTLTextureUsagePixelFormatView, which the views of only some of the
    // levels of the texture don't need.
    constexpr int kLevelCount        = 3;
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MetalImagePixelFormat(textureFormat)
                                     width:kMetalImageSize
                                    height:kMetalImageSize
                                 mipmapped:YES];
    ASSERT_EQ(static_cast<NSUInteger>(kLevelCount), descriptor.mipmapLevelCount);
    descriptor.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
    // The format of the image that reinterprets the texture needs a view of another format.
    if (MetalImageBytes(textureFormat, sizedInternalFormat, kMetalImageBackgroundColor) !=
            MetalImageBytes(textureFormat,
                            IsMetalImageBGRATexture(textureFormat) ? GL_BGRA8_EXT : GL_RGBA8,
                            kMetalImageBackgroundColor) ||
        IsMetalImageSRGB(textureFormat, internalFormat) != IsMetalImageSRGBTexture(textureFormat))
    {
        descriptor.usage |= MTLTextureUsagePixelFormatView;
    }
    ScopedMetalTextureRef textureMtl([GetMtlDevice(display) newTextureWithDescriptor:descriptor]);
    ASSERT_TRUE(textureMtl.get() != nil);
    const GLColor kLevelColors[kLevelCount] = {kMetalImageBackgroundColor, kMetalImageDrawColor,
                                               GLColor(0x11, 0x22, 0x33, 0x44)};
    for (int level = 0; level < kLevelCount; ++level)
    {
        const int levelSize = kMetalImageSize >> level;
        const std::array<GLubyte, 4> bytes =
            MetalImageBytes(textureFormat, sizedInternalFormat, kLevelColors[level]);
        std::vector<GLubyte> levelData(levelSize * levelSize * 4);
        for (size_t i = 0; i < levelData.size(); ++i)
        {
            levelData[i] = bytes[i % 4];
        }
        [textureMtl.get() replaceRegion:MTLRegionMake2D(0, 0, levelSize, levelSize)
                            mipmapLevel:level
                                  slice:0
                              withBytes:levelData.data()
                            bytesPerRow:levelSize * 4
                          bytesPerImage:levelData.size()];
    }
    EGLImageKHR image = CreateMetalImage(display, textureMtl.get(), internalFormat);
    ASSERT_EGL_SUCCESS();
    ASSERT_NE(EGL_NO_IMAGE_KHR, image);

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
    ASSERT_GL_NO_ERROR();
    const bool generateMipmapIsValid = IsMetalImageGenerateMipmapValid(sizedInternalFormat, isES3);
    glGenerateMipmap(GL_TEXTURE_2D);
    EXPECT_GL_ERROR(generateMipmapIsValid ? GL_NO_ERROR : GL_INVALID_OPERATION);

    // The levels of the texture hold the color of the image. Attaching levels other than 0 needs
    // OpenGL ES 3.0 or GL_OES_fbo_render_mipmap.
    const GLColor expectedColor =
        MetalImageReadColor(sizedInternalFormat, kMetalImageBackgroundColor);
    const bool canAttachLevels =
        generateMipmapIsValid && (isES3 || EnsureGLExtensionEnabled("GL_OES_fbo_render_mipmap"));
    for (int level = 0; level < (canAttachLevels ? kLevelCount : 1); ++level)
    {
        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, level);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        const int levelSize = kMetalImageSize >> level;
        std::vector<GLColor> actual(levelSize * levelSize);
        glReadPixels(0, 0, levelSize, levelSize, GL_RGBA, GL_UNSIGNED_BYTE, actual.data());
        ASSERT_GL_NO_ERROR();
        for (int i = 0; i < levelSize * levelSize; ++i)
        {
            // Filtering sRGB levels in linear may round.
            EXPECT_NEAR(expectedColor.R, actual[i].R, 1) << "level " << level << " pixel " << i;
            EXPECT_NEAR(expectedColor.G, actual[i].G, 1) << "level " << level << " pixel " << i;
            EXPECT_NEAR(expectedColor.B, actual[i].B, 1) << "level " << level << " pixel " << i;
            EXPECT_NEAR(expectedColor.A, actual[i].A, 1) << "level " << level << " pixel " << i;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    // The Metal texture keeps the colors of its levels, with an alpha of one in level 0 for an
    // image without alpha. The alpha bytes of the other levels are checked too.
    glFinish();
    for (int level = 0; level < kLevelCount; ++level)
    {
        const int levelSize = kMetalImageSize >> level;
        const GLColor color = level == 0 ? expectedColor : kLevelColors[level];
        const std::array<GLubyte, 4> expectedBytes =
            MetalImageBytes(textureFormat, sizedInternalFormat, color);
        std::vector<GLubyte> bytes(levelSize * levelSize * 4);
        GetTextureSliceBytes(textureMtl.get(), levelSize * 4,
                             MTLRegionMake2D(0, 0, levelSize, levelSize), level, 0, bytes);
        for (int i = 0; i < levelSize * levelSize; ++i)
        {
            const std::array<GLubyte, 4> actualBytes = {bytes[i * 4 + 0], bytes[i * 4 + 1],
                                                        bytes[i * 4 + 2], bytes[i * 4 + 3]};
            EXPECT_EQ(expectedBytes, actualBytes)
                << "Metal texture bytes of level " << level << " pixel " << i;
        }
    }

    texture.reset();
    eglDestroyImageKHR(display, image);
}

namespace
{
using ImageTestMetalArraySliceParams =
    std::tuple<PlatformParameters, MetalImageTextureFormat, MetalImageInternalFormat>;

std::string ImageTestMetalArraySlicePrint(
    const ::testing::TestParamInfo<ImageTestMetalArraySliceParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param);
    PrintMetalImageFormats(ss, std::get<1>(info.param), std::get<2>(info.param));
    return ss.str();
}

class ImageTestMetalArraySlice : public ANGLETest<ImageTestMetalArraySliceParams>
{
  protected:
    ImageTestMetalArraySlice()
    {
        setWindowWidth(kMetalImageSize);
        setWindowHeight(kMetalImageSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
    }
};

// The contents of the slice of the Metal texture that is not in the image.
const GLColor kMetalImageOtherSliceColor(0x0A, 0x1B, 0x2C, 0x3D);

// Expects the bytes of a slice of the Metal texture to hold the colors for an image of the Metal
// texture with the sized internal format.
void ExpectMetalImageTextureSliceBytes(id<MTLTexture> textureMtl,
                                       unsigned slice,
                                       MetalImageTextureFormat textureFormat,
                                       GLenum sizedInternalFormat,
                                       const std::vector<GLColor> &expected,
                                       int tolerance,
                                       const char *what)
{
    std::vector<GLubyte> bytes(kMetalImageSize * kMetalImageSize * 4);
    GetTextureSliceBytes(textureMtl, kMetalImageSize * 4,
                         MTLRegionMake2D(0, 0, kMetalImageSize, kMetalImageSize), 0, slice, bytes);
    std::vector<GLColor> actual(kMetalImageSize * kMetalImageSize);
    std::vector<GLColor> expectedBytes(kMetalImageSize * kMetalImageSize);
    for (size_t i = 0; i < actual.size(); ++i)
    {
        const std::array<GLubyte, 4> e =
            MetalImageBytes(textureFormat, sizedInternalFormat, expected[i]);
        expectedBytes[i] = GLColor(e[0], e[1], e[2], e[3]);
        actual[i] = GLColor(bytes[i * 4 + 0], bytes[i * 4 + 1], bytes[i * 4 + 2], bytes[i * 4 + 3]);
    }
    ExpectMetalImageColorsNear(expectedBytes, actual, tolerance, what);
}
}  // anonymous namespace

// Tests that an image of a slice of a 2D array Metal texture samples the colors of the slice, that
// a scissored clear writes the slice in the layout of the image, with an alpha of one in an image
// without alpha, and that the other slice keeps its bytes.
TEST_P(ImageTestMetalArraySlice, SampleThenScissoredClear)
{
    EGLDisplay display = getEGLWindow()->getDisplay();
    ANGLE_SKIP_TEST_IF(!IsGLExtensionEnabled(kOESExt) ||
                       !IsEGLDisplayExtensionEnabled(display, kBaseExt));
    ANGLE_SKIP_TEST_IF(!HasImageNativeMetalTextureExt(display));

    const MetalImageTextureFormat textureFormat   = std::get<1>(GetParam());
    const MetalImageInternalFormat internalFormat = std::get<2>(GetParam());
    const GLenum sizedInternalFormat = MetalImageSizedInternalFormat(textureFormat, internalFormat);
    ANGLE_SKIP_TEST_IF(sizedInternalFormat == GL_RGBX8_ANGLE &&
                       !IsGLExtensionEnabled("GL_ANGLE_rgbx_internal_format"));
    ANGLE_SKIP_TEST_IF(IsMetalImageSRGB(textureFormat, internalFormat));

    // Slice 0 holds kMetalImageOtherSliceColor, slice 1 holds kMetalImageBackgroundColor, in the
    // layout of the image.
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MetalImagePixelFormat(textureFormat)
                                     width:kMetalImageSize
                                    height:kMetalImageSize
                                 mipmapped:NO];
    descriptor.textureType           = MTLTextureType2DArray;
    descriptor.arrayLength           = 2;
    descriptor.usage                 = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite |
                                       MTLTextureUsageRenderTarget | MTLTextureUsagePixelFormatView;
    ScopedMetalTextureRef textureMtl([GetMtlDevice(display) newTextureWithDescriptor:descriptor]);
    ASSERT_TRUE(textureMtl.get() != nil);
    const GLColor sliceColors[] = {kMetalImageOtherSliceColor, kMetalImageBackgroundColor};
    for (unsigned slice = 0; slice < 2; ++slice)
    {
        const std::array<GLubyte, 4> sliceBytes =
            MetalImageBytes(textureFormat, sizedInternalFormat, sliceColors[slice]);
        std::vector<GLubyte> data(kMetalImageSize * kMetalImageSize * 4);
        for (size_t i = 0; i < data.size(); ++i)
        {
            data[i] = sliceBytes[i % 4];
        }
        [textureMtl.get() replaceRegion:MTLRegionMake2D(0, 0, kMetalImageSize, kMetalImageSize)
                            mipmapLevel:0
                                  slice:slice
                              withBytes:data.data()
                            bytesPerRow:kMetalImageSize * 4
                          bytesPerImage:data.size()];
    }

    std::vector<EGLint> attribs = {EGL_METAL_TEXTURE_ARRAY_SLICE_ANGLE, 1};
    if (internalFormat != MetalImageInternalFormat::None)
    {
        attribs.push_back(EGL_TEXTURE_INTERNAL_FORMAT_ANGLE);
        attribs.push_back(static_cast<EGLint>(MetalImageInternalFormatEnum(internalFormat)));
    }
    attribs.push_back(EGL_NONE);
    EGLImageKHR image =
        eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                          reinterpret_cast<EGLClientBuffer>(textureMtl.get()), attribs.data());
    ASSERT_EGL_SUCCESS();
    ASSERT_NE(EGL_NO_IMAGE_KHR, image);

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    ASSERT_GL_NO_ERROR();

    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Texture2D(), essl1_shaders::fs::Texture2D());
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, essl1_shaders::Texture2DUniform()), 0);
    glViewport(0, 0, kMetalImageSize, kMetalImageSize);
    drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
    const std::vector<GLColor> expectedSample(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat, kMetalImageBackgroundColor));
    ExpectMetalImageColorsNear(expectedSample, ReadMetalImageFramebuffer(), 0, "Sampling");
    ASSERT_GL_NO_ERROR();

    GLFramebuffer framebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    const Vector4 clearColor = kMetalImageDrawColor.toNormalizedVector();
    glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
    glEnable(GL_SCISSOR_TEST);
    glScissor(kMetalImageScissorX, kMetalImageScissorY, kMetalImageScissorWidth,
              kMetalImageScissorHeight);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    ASSERT_GL_NO_ERROR();

    const std::vector<GLColor> expected =
        ExpectedMetalImageColorsAfterScissoredWrite(sizedInternalFormat, kMetalImageDrawColor);
    ExpectMetalImageColorsNear(expected, ReadMetalImageFramebuffer(), 1, "GL readback");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glFinish();
    ExpectMetalImageTextureSliceBytes(textureMtl.get(), 1, textureFormat, sizedInternalFormat,
                                      expected, 1, "Metal texture bytes of the image slice");
    const std::vector<GLColor> otherSlice(kMetalImageSize * kMetalImageSize,
                                          kMetalImageOtherSliceColor);
    ExpectMetalImageTextureSliceBytes(textureMtl.get(), 0, textureFormat, sizedInternalFormat,
                                      otherSlice, 0, "Metal texture bytes of the other slice");

    framebuffer.reset();
    texture.reset();
    eglDestroyImageKHR(display, image);
}

// The tests below use images whose GL format is an sRGB format, of Metal textures with or without
// an sRGB pixel format. Sampling converts the colors of such an image from sRGB to linear (OpenGL
// ES 3.0 section 3.8.16), clears convert them from linear to sRGB (section 4.1.8), and glReadPixels
// returns them as they are stored.
namespace
{
using ImageTestMetalSRGBParams = std::tuple<PlatformParameters,
                                            MetalImageTextureFormat,
                                            MetalImageInternalFormat,
                                            MetalImageRobustInit>;

std::string ImageTestMetalSRGBPrint(const ::testing::TestParamInfo<ImageTestMetalSRGBParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param);
    PrintMetalImageFormats(ss, std::get<1>(info.param), std::get<2>(info.param));
    PrintMetalImageRobustInit(ss, std::get<3>(info.param));
    return ss.str();
}

GLubyte MetalImageSRGBToLinear(GLubyte value)
{
    const float c      = value / 255.0f;
    const float linear = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
    return static_cast<GLubyte>(std::lround(linear * 255.0f));
}

GLubyte MetalImageLinearToSRGB(GLubyte value)
{
    const float c       = value / 255.0f;
    const float encoded = c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
    return static_cast<GLubyte>(std::lround(encoded * 255.0f));
}

class ImageTestMetalSRGB : public ANGLETest<ImageTestMetalSRGBParams>
{
  protected:
    ImageTestMetalSRGB()
    {
        setWindowWidth(kMetalImageSize);
        setWindowHeight(kMetalImageSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setRobustResourceInit(std::get<3>(GetParam()) == MetalImageRobustInit::Enabled);
    }

    MetalImageTextureFormat textureFormat() const { return std::get<1>(GetParam()); }
    MetalImageInternalFormat internalFormat() const { return std::get<2>(GetParam()); }
    GLenum sizedInternalFormat() const
    {
        return MetalImageSizedInternalFormat(textureFormat(), internalFormat());
    }

    void createImageTexture()
    {
        EGLDisplay display = getEGLWindow()->getDisplay();
        mTextureMtl = CreateMetalImageTexture(display, textureFormat(), sizedInternalFormat());
        ASSERT_TRUE(mTextureMtl.get() != nil);
        mImage = CreateMetalImage(display, mTextureMtl.get(), internalFormat());
        ASSERT_EGL_SUCCESS();
        ASSERT_NE(EGL_NO_IMAGE_KHR, mImage);
        glBindTexture(GL_TEXTURE_2D, mTexture);
        glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, mImage);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        ASSERT_GL_NO_ERROR();
    }

    // Expects sampling the image to return the colors, stored in sRGB, converted to linear.
    void expectSampledColors(const std::vector<GLColor> &stored)
    {
        ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Texture2D(), essl1_shaders::fs::Texture2D());
        glUseProgram(program);
        glUniform1i(glGetUniformLocation(program, essl1_shaders::Texture2DUniform()), 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, kMetalImageSize, kMetalImageSize);
        glBindTexture(GL_TEXTURE_2D, mTexture);
        drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
        std::vector<GLColor> expected(stored.size());
        for (size_t i = 0; i < stored.size(); ++i)
        {
            const GLColor color = MetalImageReadColor(sizedInternalFormat(), stored[i]);
            expected[i] = GLColor(MetalImageSRGBToLinear(color.R), MetalImageSRGBToLinear(color.G),
                                  MetalImageSRGBToLinear(color.B), color.A);
        }
        ExpectMetalImageColorsNear(expected, ReadMetalImageFramebuffer(), 1, "Sampling");
        ASSERT_GL_NO_ERROR();
    }

    void expectTextureBytes(const std::vector<GLColor> &stored, int tolerance)
    {
        glFinish();
        std::vector<GLColor> expected(stored.size());
        for (size_t i = 0; i < stored.size(); ++i)
        {
            expected[i] = MetalImageReadColor(sizedInternalFormat(), stored[i]);
        }
        ExpectMetalImageTextureBytes(mTextureMtl.get(), textureFormat(), sizedInternalFormat(),
                                     expected, tolerance);
    }

    void testTearDown() override
    {
        mTexture.reset();
        if (mImage != EGL_NO_IMAGE_KHR)
        {
            eglDestroyImageKHR(getEGLWindow()->getDisplay(), mImage);
        }
    }

    bool isSupported() const
    {
        EGLDisplay display = getEGLWindow()->getDisplay();
        // sRGB textures need OpenGL ES 3.0 or GL_EXT_sRGB. Without an internal format, the image of
        // a Metal texture without an sRGB pixel format has no sRGB GL format.
        return IsGLExtensionEnabled(kOESExt) && IsEGLDisplayExtensionEnabled(display, kBaseExt) &&
               HasImageNativeMetalTextureExt(display) &&
               (getClientMajorVersion() >= 3 || EnsureGLExtensionEnabled("GL_EXT_sRGB")) &&
               IsMetalImageSRGB(textureFormat(), internalFormat());
    }

    ScopedMetalTextureRef mTextureMtl;
    EGLImageKHR mImage = EGL_NO_IMAGE_KHR;
    GLTexture mTexture;
};
}  // anonymous namespace

// Tests that sampling an sRGB image returns the colors of the Metal texture in the layout of the
// image, converted to linear, with an alpha of one in an image without alpha.
TEST_P(ImageTestMetalSRGB, Sample)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(createImageTexture());

    const std::vector<GLColor> stored(kMetalImageSize * kMetalImageSize,
                                      kMetalImageBackgroundColor);
    expectSampledColors(stored);
    expectTextureBytes(stored, 0);
}

// Tests that glTexSubImage2D into an sRGB image, from client memory and from a pixel unpack buffer,
// with data of a linear and of an sRGB format, stores the uploaded values in the layout of the
// image (OpenGL ES 3.0 section 3.8.3 doesn't convert them), and generates GL_INVALID_OPERATION and
// keeps the image for the data formats that are not valid for the GL format of the image
// (IsMetalImageUploadValid()).
TEST_P(ImageTestMetalSRGB, TexSubImage)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(createImageTexture());

    const bool isES3        = getClientMajorVersion() >= 3;
    const bool hasAlpha     = MetalImageHasAlpha(sizedInternalFormat());
    const size_t pixelBytes = hasAlpha ? 4 : 3;
    // Pixel unpack buffers need ES 3.0 or GL_NV_pixel_buffer_object. Without them, all of the rows
    // are from client memory.
    const bool hasUnpackBuffers = isES3 || EnsureGLExtensionEnabled("GL_NV_pixel_buffer_object");
    // The sRGB data formats need GL_EXT_sRGB, on ES 3.0 too.
    std::vector<MetalImageUploadFormat> uploadFormats = {
        hasAlpha ? MetalImageUploadFormat::RGBAUnsignedByte
                 : MetalImageUploadFormat::RGBUnsignedByte};
    if (EnsureGLExtensionEnabled("GL_EXT_sRGB"))
    {
        uploadFormats.push_back(hasAlpha ? MetalImageUploadFormat::SRGBAlphaUnsignedByte
                                         : MetalImageUploadFormat::SRGBUnsignedByte);
    }

    std::vector<GLColor> stored(kMetalImageSize * kMetalImageSize, kMetalImageBackgroundColor);
    for (size_t pass = 0; pass < uploadFormats.size(); ++pass)
    {
        const MetalImageUploadFormat uploadFormat = uploadFormats[pass];
        const GLenum format                       = MetalImageUploadGLFormat(uploadFormat);
        SCOPED_TRACE(testing::Message() << "Data format 0x" << std::hex << format);
        const bool isValid = IsMetalImageUploadValid(sizedInternalFormat(), uploadFormat, isES3,
                                                     /*hasRequiredInternalFormat=*/false);
        // Colors of each pass that differ from the ones of the other passes. Rows of 4 pixels of 3
        // or 4 bytes need no padding for the default GL_UNPACK_ALIGNMENT of 4.
        std::vector<GLColor> uploaded(stored.size());
        std::vector<GLubyte> data(kMetalImageSize * kMetalImageSize * pixelBytes);
        for (int i = 0; i < kMetalImageSize * kMetalImageSize; ++i)
        {
            uploaded[i]              = MetalImageUploadColor(i + static_cast<int>(pass) * 0x20);
            const GLubyte channels[] = {uploaded[i].R, uploaded[i].G, uploaded[i].B, uploaded[i].A};
            for (size_t c = 0; c < pixelBytes; ++c)
            {
                data[i * pixelBytes + c] = channels[c];
            }
        }

        // The first half of the rows from client memory, the second half from a pixel unpack
        // buffer.
        const int halfHeight   = kMetalImageSize / 2;
        const size_t halfBytes = data.size() / 2;
        glBindTexture(GL_TEXTURE_2D, mTexture);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, kMetalImageSize, halfHeight, format,
                        GL_UNSIGNED_BYTE, data.data());
        EXPECT_GL_ERROR(isValid ? GL_NO_ERROR : GL_INVALID_OPERATION);
        GLBuffer unpackBuffer;
        if (hasUnpackBuffers)
        {
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpackBuffer);
            glBufferData(GL_PIXEL_UNPACK_BUFFER, halfBytes, data.data() + halfBytes,
                         GL_STATIC_DRAW);
        }
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, halfHeight, kMetalImageSize, halfHeight, format,
                        GL_UNSIGNED_BYTE, hasUnpackBuffers ? nullptr : data.data() + halfBytes);
        EXPECT_GL_ERROR(isValid ? GL_NO_ERROR : GL_INVALID_OPERATION);
        if (hasUnpackBuffers)
        {
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        }

        if (isValid)
        {
            stored = uploaded;
        }
        expectSampledColors(stored);
        expectTextureBytes(stored, 0);
    }
}

// Tests that a clear of an sRGB image writes the clear color converted to sRGB, in the layout of
// the image, with an alpha of one in an image without alpha, and that glReadPixels returns the
// stored values. The images of these Metal textures are renderable, so the texture targets of an
// image with GL_SRGB8, which is not color-renderable as a texture of its own (OpenGL ES 3.0 section
// 3.8.3, table 3.13), are color-renderable too (OES_EGL_image).
TEST_P(ImageTestMetalSRGB, Clear)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    ASSERT_NO_FATAL_FAILURE(createImageTexture());

    GLFramebuffer framebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mTexture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
    const Vector4 clearColor = kMetalImageDrawColor.toNormalizedVector();
    glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
    glClear(GL_COLOR_BUFFER_BIT);
    ASSERT_GL_NO_ERROR();

    const GLColor storedColor(MetalImageLinearToSRGB(kMetalImageDrawColor.R),
                              MetalImageLinearToSRGB(kMetalImageDrawColor.G),
                              MetalImageLinearToSRGB(kMetalImageDrawColor.B),
                              kMetalImageDrawColor.A);
    const std::vector<GLColor> stored(kMetalImageSize * kMetalImageSize, storedColor);
    const std::vector<GLColor> expected(kMetalImageSize * kMetalImageSize,
                                        MetalImageReadColor(sizedInternalFormat(), storedColor));
    ExpectMetalImageColorsNear(expected, ReadMetalImageFramebuffer(), 1, "GL readback");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    expectTextureBytes(stored, 1);
}

namespace
{
// The drawing buffer pattern: the images of a ring of IOSurface drawing buffers are bound to one
// texture in turn. Each frame writes the bound image, binds the image of the next drawing buffer,
// which releases the written image, and reads the IOSurface of the written image.
constexpr size_t kDrawingBufferCount   = 3;
constexpr int kDrawingBufferFrameCount = 7;

// How a frame writes the drawing buffer.
enum class DrawingBufferWrite
{
    // Nothing writes the drawing buffer.
    None,
    Clear,
    Draw,
    // A draw into the rows of the lower half, which leaves the other rows as they are.
    ScissoredDraw,
    // A blit from a single sampled renderbuffer.
    Blit,
    // A blit from a multisampled renderbuffer, which resolves it.
    Resolve,
    // A clear, then an invalidate of the drawing buffer.
    ClearThenInvalidate,
};

// Whether a drawing buffer keeps its image, or gets a new image of a new Metal texture of its
// IOSurface each time it is bound.
enum class DrawingBufferImages
{
    Kept,
    NewForEachBind,
};

using ImageTestMetalDrawingBuffersParams = std::tuple<PlatformParameters,
                                                      MetalImageInternalFormat,
                                                      DrawingBufferWrite,
                                                      DrawingBufferImages,
                                                      MetalImageRobustInit>;

std::string ImageTestMetalDrawingBuffersPrint(
    const ::testing::TestParamInfo<ImageTestMetalDrawingBuffersParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param);
    PrintMetalImageFormats(ss, MetalImageTextureFormat::BGRA8Unorm, std::get<1>(info.param));
    switch (std::get<2>(info.param))
    {
        case DrawingBufferWrite::None:
            ss << "_NoWrite";
            break;
        case DrawingBufferWrite::Clear:
            ss << "_Clear";
            break;
        case DrawingBufferWrite::Draw:
            ss << "_Draw";
            break;
        case DrawingBufferWrite::ScissoredDraw:
            ss << "_ScissoredDraw";
            break;
        case DrawingBufferWrite::Blit:
            ss << "_Blit";
            break;
        case DrawingBufferWrite::Resolve:
            ss << "_Resolve";
            break;
        case DrawingBufferWrite::ClearThenInvalidate:
            ss << "_ClearThenInvalidate";
            break;
    }
    ss << (std::get<3>(info.param) == DrawingBufferImages::Kept ? "_KeptImages"
                                                                : "_NewImageForEachBind");
    PrintMetalImageRobustInit(ss, std::get<4>(info.param));
    return ss.str();
}

// Holds a reference to an IOSurface.
class ScopedDrawingBufferIOSurface : angle::NonCopyable
{
  public:
    ScopedDrawingBufferIOSurface() = default;
    explicit ScopedDrawingBufferIOSurface(IOSurfaceRef surface) : mSurface(surface) {}
    ScopedDrawingBufferIOSurface(ScopedDrawingBufferIOSurface &&other)
        : mSurface(std::exchange(other.mSurface, nullptr))
    {}
    ~ScopedDrawingBufferIOSurface()
    {
        if (mSurface)
        {
            CFRelease(mSurface);
        }
    }
    ScopedDrawingBufferIOSurface &operator=(ScopedDrawingBufferIOSurface &&other)
    {
        if (mSurface)
        {
            CFRelease(mSurface);
        }
        mSurface = std::exchange(other.mSurface, nullptr);
        return *this;
    }
    IOSurfaceRef get() const { return mSurface; }

  private:
    IOSurfaceRef mSurface = nullptr;
};

// Makes a 'BGRA' IOSurface that holds kMetalImageBackgroundColor in B, G, R, A order.
ScopedDrawingBufferIOSurface CreateDrawingBufferIOSurface()
{
    CFMutableDictionaryRef dictionary = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    auto addInteger = [dictionary](CFStringRef key, int32_t value) {
        CFNumberRef number = CFNumberCreate(nullptr, kCFNumberSInt32Type, &value);
        CFDictionaryAddValue(dictionary, key, number);
        CFRelease(number);
    };
    addInteger(kIOSurfaceWidth, kMetalImageSize);
    addInteger(kIOSurfaceHeight, kMetalImageSize);
    addInteger(kIOSurfacePixelFormat, 'BGRA');
    addInteger(kIOSurfaceBytesPerElement, 4);
    ScopedDrawingBufferIOSurface surface(IOSurfaceCreate(dictionary));
    CFRelease(dictionary);
    if (!surface.get())
    {
        return surface;
    }
    IOSurfaceLock(surface.get(), 0, nullptr);
    uint8_t *base         = static_cast<uint8_t *>(IOSurfaceGetBaseAddress(surface.get()));
    const size_t rowBytes = IOSurfaceGetBytesPerRow(surface.get());
    const GLColor &color  = kMetalImageBackgroundColor;
    for (int y = 0; y < kMetalImageSize; ++y)
    {
        for (int x = 0; x < kMetalImageSize; ++x)
        {
            uint8_t *pixel = ANGLE_UNSAFE_TODO(base + y * rowBytes + x * 4);
            ANGLE_UNSAFE_TODO(pixel[0] = color.B);
            ANGLE_UNSAFE_TODO(pixel[1] = color.G);
            ANGLE_UNSAFE_TODO(pixel[2] = color.R);
            ANGLE_UNSAFE_TODO(pixel[3] = color.A);
        }
    }
    IOSurfaceUnlock(surface.get(), 0, nullptr);
    return surface;
}

// Reads the B, G, R, A bytes of the IOSurface as colors of R, G, B, A.
std::vector<GLColor> ReadDrawingBufferIOSurface(IOSurfaceRef surface)
{
    std::vector<GLColor> colors(kMetalImageSize * kMetalImageSize);
    IOSurfaceLock(surface, kIOSurfaceLockReadOnly, nullptr);
    const uint8_t *base   = static_cast<const uint8_t *>(IOSurfaceGetBaseAddress(surface));
    const size_t rowBytes = IOSurfaceGetBytesPerRow(surface);
    for (int y = 0; y < kMetalImageSize; ++y)
    {
        for (int x = 0; x < kMetalImageSize; ++x)
        {
            const uint8_t *pixel = ANGLE_UNSAFE_TODO(base + y * rowBytes + x * 4);
            colors[y * kMetalImageSize + x] =
                ANGLE_UNSAFE_TODO(GLColor(pixel[2], pixel[1], pixel[0], pixel[3]));
        }
    }
    IOSurfaceUnlock(surface, kIOSurfaceLockReadOnly, nullptr);
    return colors;
}

// A color with distinct channels for each frame.
GLColor DrawingBufferFrameColor(int frame)
{
    return GLColor(
        static_cast<GLubyte>(0x10 + 0x20 * frame), static_cast<GLubyte>(0xE0 - 0x10 * frame),
        static_cast<GLubyte>(0x48 + 0x08 * frame), static_cast<GLubyte>(0x30 + 0x18 * frame));
}

class ImageTestMetalDrawingBuffers : public ANGLETest<ImageTestMetalDrawingBuffersParams>
{
  protected:
    ImageTestMetalDrawingBuffers()
    {
        setWindowWidth(kMetalImageSize);
        setWindowHeight(kMetalImageSize);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setRobustResourceInit(robustInit());
    }

    MetalImageInternalFormat internalFormat() const { return std::get<1>(GetParam()); }
    DrawingBufferWrite write() const { return std::get<2>(GetParam()); }
    DrawingBufferImages images() const { return std::get<3>(GetParam()); }
    bool robustInit() const { return std::get<4>(GetParam()) == MetalImageRobustInit::Enabled; }
    GLenum sizedInternalFormat() const
    {
        return MetalImageSizedInternalFormat(MetalImageTextureFormat::BGRA8Unorm, internalFormat());
    }

    bool isSupported()
    {
        EGLDisplay display = getEGLWindow()->getDisplay();
        if (!IsGLExtensionEnabled(kOESExt) || !IsEGLDisplayExtensionEnabled(display, kBaseExt) ||
            !HasImageNativeMetalTextureExt(display))
        {
            return false;
        }
        if (getClientMajorVersion() >= 3)
        {
            return true;
        }
        switch (write())
        {
            case DrawingBufferWrite::Blit:
                return EnsureGLExtensionEnabled("GL_ANGLE_framebuffer_blit") &&
                       EnsureGLExtensionEnabled("GL_OES_rgb8_rgba8");
            case DrawingBufferWrite::Resolve:
                return EnsureGLExtensionEnabled("GL_ANGLE_framebuffer_blit") &&
                       EnsureGLExtensionEnabled("GL_ANGLE_framebuffer_multisample") &&
                       EnsureGLExtensionEnabled("GL_OES_rgb8_rgba8");
            case DrawingBufferWrite::ClearThenInvalidate:
                return EnsureGLExtensionEnabled("GL_EXT_discard_framebuffer");
            default:
                return true;
        }
    }

    // Binds the image of the drawing buffer to the drawing buffer texture, which releases the image
    // that the texture had.
    void bindDrawingBuffer(size_t index)
    {
        EGLDisplay display = getEGLWindow()->getDisplay();
        if (mImages[index] == EGL_NO_IMAGE_KHR || images() == DrawingBufferImages::NewForEachBind)
        {
            if (mImages[index] != EGL_NO_IMAGE_KHR)
            {
                eglDestroyImageKHR(display, mImages[index]);
                mImages[index] = EGL_NO_IMAGE_KHR;
            }
            MTLTextureDescriptor *descriptor =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                   width:kMetalImageSize
                                                                  height:kMetalImageSize
                                                               mipmapped:NO];
            descriptor.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
            ScopedMetalTextureRef textureMtl([GetMtlDevice(display)
                newTextureWithDescriptor:descriptor
                               iosurface:mSurfaces[index].get()
                                   plane:0]);
            ASSERT_TRUE(textureMtl.get() != nil);
            mImages[index] = CreateMetalImage(display, textureMtl.get(), internalFormat());
            ASSERT_EGL_SUCCESS();
            ASSERT_NE(EGL_NO_IMAGE_KHR, mImages[index]);
        }
        glBindTexture(GL_TEXTURE_2D, mTexture);
        glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, mImages[index]);
        glBindTexture(GL_TEXTURE_2D, 0);
        ASSERT_GL_NO_ERROR();
    }

    void blit()
    {
        if (getClientMajorVersion() >= 3)
        {
            glBlitFramebuffer(0, 0, kMetalImageSize, kMetalImageSize, 0, 0, kMetalImageSize,
                              kMetalImageSize, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
        else
        {
            glBlitFramebufferANGLE(0, 0, kMetalImageSize, kMetalImageSize, 0, 0, kMetalImageSize,
                                   kMetalImageSize, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
    }

    // Writes the drawing buffer, which is the color attachment of mFramebuffer. Returns the colors
    // that GL reads from the drawing buffer after the write, given the colors before it.
    std::optional<std::vector<GLColor>> writeDrawingBuffer(
        int frame,
        const std::optional<std::vector<GLColor>> &before)
    {
        const GLColor color      = DrawingBufferFrameColor(frame);
        const GLColor readColor  = MetalImageReadColor(sizedInternalFormat(), color);
        const Vector4 normalized = color.toNormalizedVector();
        const std::vector<GLColor> all(kMetalImageSize * kMetalImageSize, readColor);
        glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffer);
        glViewport(0, 0, kMetalImageSize, kMetalImageSize);
        switch (write())
        {
            case DrawingBufferWrite::None:
            {
                if (!before)
                {
                    return std::nullopt;
                }
                // An image without alpha reads alpha as one.
                std::vector<GLColor> after = *before;
                for (GLColor &c : after)
                {
                    c = MetalImageReadColor(sizedInternalFormat(), c);
                }
                return after;
            }
            case DrawingBufferWrite::Clear:
                glClearColor(normalized[0], normalized[1], normalized[2], normalized[3]);
                glClear(GL_COLOR_BUFFER_BIT);
                return all;
            case DrawingBufferWrite::Draw:
            case DrawingBufferWrite::ScissoredDraw:
            {
                glUseProgram(mProgram);
                glUniform4fv(mColorLocation, 1, normalized.data());
                if (write() == DrawingBufferWrite::ScissoredDraw)
                {
                    glEnable(GL_SCISSOR_TEST);
                    glScissor(0, 0, kMetalImageSize, kMetalImageSize / 2);
                }
                drawQuad(mProgram, essl1_shaders::PositionAttrib(), 0.5f);
                glDisable(GL_SCISSOR_TEST);
                if (write() == DrawingBufferWrite::Draw)
                {
                    return all;
                }
                if (!before)
                {
                    return std::nullopt;
                }
                // Row 0 of the texture is row 0 of the IOSurface.
                std::vector<GLColor> after = *before;
                for (size_t i = 0; i < after.size(); ++i)
                {
                    const bool written =
                        static_cast<int>(i) / kMetalImageSize < kMetalImageSize / 2;
                    after[i] =
                        MetalImageReadColor(sizedInternalFormat(), written ? color : after[i]);
                }
                return after;
            }
            case DrawingBufferWrite::Blit:
            case DrawingBufferWrite::Resolve:
            {
                // The color buffer of the source framebuffer has the alpha of the image.
                const GLenum sourceFormat =
                    MetalImageHasAlpha(sizedInternalFormat()) ? GL_RGBA8_OES : GL_RGB8_OES;
                GLRenderbuffer renderbuffer;
                glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
                if (write() == DrawingBufferWrite::Resolve)
                {
                    if (getClientMajorVersion() >= 3)
                    {
                        glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, sourceFormat,
                                                         kMetalImageSize, kMetalImageSize);
                    }
                    else
                    {
                        glRenderbufferStorageMultisampleANGLE(GL_RENDERBUFFER, 4, sourceFormat,
                                                              kMetalImageSize, kMetalImageSize);
                    }
                }
                else
                {
                    glRenderbufferStorage(GL_RENDERBUFFER, sourceFormat, kMetalImageSize,
                                          kMetalImageSize);
                }
                GLFramebuffer source;
                glBindFramebuffer(GL_FRAMEBUFFER, source);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                          renderbuffer);
                EXPECT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
                glClearColor(normalized[0], normalized[1], normalized[2], normalized[3]);
                glClear(GL_COLOR_BUFFER_BIT);
                glBindFramebuffer(GL_READ_FRAMEBUFFER_ANGLE, source);
                glBindFramebuffer(GL_DRAW_FRAMEBUFFER_ANGLE, mFramebuffer);
                blit();
                glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffer);
                return all;
            }
            case DrawingBufferWrite::ClearThenInvalidate:
            {
                glClearColor(normalized[0], normalized[1], normalized[2], normalized[3]);
                glClear(GL_COLOR_BUFFER_BIT);
                const GLenum attachment = GL_COLOR_ATTACHMENT0;
                if (getClientMajorVersion() >= 3)
                {
                    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &attachment);
                }
                else
                {
                    glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &attachment);
                }
                // OpenGL ES 3.0 section 4.5 leaves the invalidated contents undefined. Robust
                // resource initialization initializes them to zero when the image is released.
                if (!robustInit())
                {
                    return std::nullopt;
                }
                return std::vector<GLColor>(
                    kMetalImageSize * kMetalImageSize,
                    MetalImageReadColor(sizedInternalFormat(), GLColor::transparentBlack));
            }
        }
        return std::nullopt;
    }

    // Expects the image of the released drawing buffer to hold the colors, both in its IOSurface
    // and through GL, read with another texture that the image is bound to.
    void expectReleasedDrawingBuffer(size_t index, const std::vector<GLColor> &expected)
    {
        std::vector<GLColor> expectedBytes(expected.size());
        for (size_t i = 0; i < expected.size(); ++i)
        {
            const std::array<GLubyte, 4> e = MetalImageBytes(MetalImageTextureFormat::BGRA8Unorm,
                                                             sizedInternalFormat(), expected[i]);
            // MetalImageBytes() gives the B, G, R, A order of the IOSurface, which
            // ReadDrawingBufferIOSurface() reads back as R, G, B, A.
            expectedBytes[i] = GLColor(e[2], e[1], e[0], e[3]);
        }
        ExpectMetalImageColorsNear(expectedBytes,
                                   ReadDrawingBufferIOSurface(mSurfaces[index].get()), 1,
                                   "IOSurface bytes");

        GLTexture texture;
        glBindTexture(GL_TEXTURE_2D, texture);
        glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, mImages[index]);
        glBindTexture(GL_TEXTURE_2D, 0);
        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        ExpectMetalImageColorsNear(expected, ReadMetalImageFramebuffer(), 1,
                                   "GL readback with another texture");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        ASSERT_GL_NO_ERROR();
    }

    void testSetUp() override
    {
        for (ScopedDrawingBufferIOSurface &surface : mSurfaces)
        {
            surface = CreateDrawingBufferIOSurface();
        }
    }

    void testTearDown() override
    {
        mFramebuffer.reset();
        mTexture.reset();
        for (EGLImageKHR &image : mImages)
        {
            if (image != EGL_NO_IMAGE_KHR)
            {
                eglDestroyImageKHR(getEGLWindow()->getDisplay(), image);
                image = EGL_NO_IMAGE_KHR;
            }
        }
    }

    std::array<ScopedDrawingBufferIOSurface, kDrawingBufferCount> mSurfaces;
    std::array<EGLImageKHR, kDrawingBufferCount> mImages = {EGL_NO_IMAGE_KHR, EGL_NO_IMAGE_KHR,
                                                            EGL_NO_IMAGE_KHR};
    GLTexture mTexture;
    GLFramebuffer mFramebuffer;
    GLuint mProgram      = 0;
    GLint mColorLocation = -1;
};
}  // anonymous namespace

// Tests that the images of IOSurface drawing buffers that are bound to one texture in turn hold
// what each frame wrote, in the B, G, R, A or B, G, R, X layout of the IOSurface, once the next
// image is bound. An image without alpha keeps an alpha of one in the IOSurface.
TEST_P(ImageTestMetalDrawingBuffers, BindNextImageEachFrame)
{
    ANGLE_SKIP_TEST_IF(!isSupported());
    for (const ScopedDrawingBufferIOSurface &surface : mSurfaces)
    {
        ASSERT_NE(surface.get(), nullptr);
    }

    ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Simple(), essl1_shaders::fs::UniformColor());
    mProgram       = program;
    mColorLocation = glGetUniformLocation(program, essl1_shaders::ColorUniform());
    ASSERT_NE(-1, mColorLocation);

    glBindTexture(GL_TEXTURE_2D, mTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);
    ASSERT_NO_FATAL_FAILURE(bindDrawingBuffer(0));
    glBindFramebuffer(GL_FRAMEBUFFER, mFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mTexture, 0);
    ASSERT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);

    // The colors that GL reads from each drawing buffer, if they are defined.
    std::array<std::optional<std::vector<GLColor>>, kDrawingBufferCount> contents;
    contents.fill(std::vector<GLColor>(
        kMetalImageSize * kMetalImageSize,
        MetalImageReadColor(sizedInternalFormat(), kMetalImageBackgroundColor)));

    for (int frame = 0; frame < kDrawingBufferFrameCount; ++frame)
    {
        SCOPED_TRACE(testing::Message() << "frame " << frame);
        const size_t index = frame % kDrawingBufferCount;
        contents[index]    = writeDrawingBuffer(frame, contents[index]);
        ASSERT_GL_NO_ERROR();

        ASSERT_NO_FATAL_FAILURE(bindDrawingBuffer((frame + 1) % kDrawingBufferCount));
        glFinish();
        if (contents[index])
        {
            ASSERT_NO_FATAL_FAILURE(expectReleasedDrawingBuffer(index, *contents[index]));
        }
    }
}

namespace
{
auto MetalImageTextureFormats()
{
    return testing::Values(MetalImageTextureFormat::RGBA8Unorm, MetalImageTextureFormat::BGRA8Unorm,
                           MetalImageTextureFormat::RGBA8UnormSRGB,
                           MetalImageTextureFormat::BGRA8UnormSRGB);
}

auto MetalImageInternalFormats()
{
    return testing::Values(MetalImageInternalFormat::None, MetalImageInternalFormat::RGB,
                           MetalImageInternalFormat::RGBA, MetalImageInternalFormat::BGRA,
                           MetalImageInternalFormat::RGB8, MetalImageInternalFormat::RGBA8,
                           MetalImageInternalFormat::BGRA8, MetalImageInternalFormat::RGBX8);
}

auto MetalImageSRGBInternalFormats()
{
    return testing::Values(MetalImageInternalFormat::None, MetalImageInternalFormat::SRGB,
                           MetalImageInternalFormat::SRGBAlpha, MetalImageInternalFormat::SRGB8,
                           MetalImageInternalFormat::SRGB8Alpha8);
}

auto MetalImageAllInternalFormats()
{
    return testing::Values(MetalImageInternalFormat::None, MetalImageInternalFormat::RGB,
                           MetalImageInternalFormat::RGBA, MetalImageInternalFormat::BGRA,
                           MetalImageInternalFormat::RGB8, MetalImageInternalFormat::RGBA8,
                           MetalImageInternalFormat::BGRA8, MetalImageInternalFormat::RGBX8,
                           MetalImageInternalFormat::SRGB, MetalImageInternalFormat::SRGBAlpha,
                           MetalImageInternalFormat::SRGB8, MetalImageInternalFormat::SRGB8Alpha8);
}
}  // anonymous namespace

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalTargets);
ANGLE_INSTANTIATE_TEST_COMBINE_4(ImageTestMetalTargets,
                                 ImageTestMetalTargetsPrint,
                                 MetalImageTextureFormats(),
                                 MetalImageInternalFormats(),
                                 testing::Values(MetalImageTargets::Texture,
                                                 MetalImageTargets::Renderbuffer,
                                                 MetalImageTargets::TwoTextures,
                                                 MetalImageTargets::TextureAndRenderbuffer),
                                 MetalImageRobustInits(),
                                 ES2_METAL(),
                                 ES3_METAL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalTextureTargets);
ANGLE_INSTANTIATE_TEST_COMBINE_4(ImageTestMetalTextureTargets,
                                 ImageTestMetalTargetsPrint,
                                 MetalImageTextureFormats(),
                                 MetalImageInternalFormats(),
                                 testing::Values(MetalImageTargets::Texture,
                                                 MetalImageTargets::TwoTextures,
                                                 MetalImageTargets::TextureAndRenderbuffer),
                                 MetalImageRobustInits(),
                                 ES2_METAL(),
                                 ES3_METAL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalBlitTargets);
ANGLE_INSTANTIATE_TEST_COMBINE_4(ImageTestMetalBlitTargets,
                                 ImageTestMetalTargetsPrint,
                                 MetalImageTextureFormats(),
                                 MetalImageInternalFormats(),
                                 testing::Values(MetalImageTargets::Texture,
                                                 MetalImageTargets::Renderbuffer,
                                                 MetalImageTargets::TwoTextures,
                                                 MetalImageTargets::TextureAndRenderbuffer),
                                 MetalImageRobustInits(),
                                 ES3_METAL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalRobustInitTargets);
ANGLE_INSTANTIATE_TEST_COMBINE_4(ImageTestMetalRobustInitTargets,
                                 ImageTestMetalTargetsPrint,
                                 MetalImageTextureFormats(),
                                 MetalImageInternalFormats(),
                                 testing::Values(MetalImageTargets::Texture,
                                                 MetalImageTargets::Renderbuffer,
                                                 MetalImageTargets::TwoTextures,
                                                 MetalImageTargets::TextureAndRenderbuffer),
                                 testing::Values(MetalImageRobustInit::Enabled),
                                 ES2_METAL(),
                                 ES3_METAL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalUnused);
ANGLE_INSTANTIATE_TEST_COMBINE_3(ImageTestMetalUnused,
                                 ImageTestMetalUnusedPrint,
                                 MetalImageTextureFormats(),
                                 MetalImageAllInternalFormats(),
                                 MetalImageRobustInits(),
                                 ES2_METAL(),
                                 ES3_METAL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalMipmapped);
ANGLE_INSTANTIATE_TEST_COMBINE_3(ImageTestMetalMipmapped,
                                 ImageTestMetalUnusedPrint,
                                 MetalImageTextureFormats(),
                                 MetalImageAllInternalFormats(),
                                 MetalImageRobustInits(),
                                 ES2_METAL(),
                                 ES3_METAL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalArraySlice);
ANGLE_INSTANTIATE_TEST_COMBINE_2(ImageTestMetalArraySlice,
                                 ImageTestMetalArraySlicePrint,
                                 MetalImageTextureFormats(),
                                 MetalImageInternalFormats(),
                                 ES2_METAL(),
                                 ES3_METAL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalSRGB);
ANGLE_INSTANTIATE_TEST_COMBINE_3(ImageTestMetalSRGB,
                                 ImageTestMetalSRGBPrint,
                                 MetalImageTextureFormats(),
                                 MetalImageSRGBInternalFormats(),
                                 MetalImageRobustInits(),
                                 ES2_METAL(),
                                 ES3_METAL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalDrawingBuffers);
ANGLE_INSTANTIATE_TEST_COMBINE_4(ImageTestMetalDrawingBuffers,
                                 ImageTestMetalDrawingBuffersPrint,
                                 testing::Values(MetalImageInternalFormat::None,
                                                 MetalImageInternalFormat::BGRA,
                                                 MetalImageInternalFormat::BGRA8,
                                                 MetalImageInternalFormat::RGB,
                                                 MetalImageInternalFormat::RGB8),
                                 testing::Values(DrawingBufferWrite::None,
                                                 DrawingBufferWrite::Clear,
                                                 DrawingBufferWrite::Draw,
                                                 DrawingBufferWrite::ScissoredDraw,
                                                 DrawingBufferWrite::Blit,
                                                 DrawingBufferWrite::Resolve,
                                                 DrawingBufferWrite::ClearThenInvalidate),
                                 testing::Values(DrawingBufferImages::Kept,
                                                 DrawingBufferImages::NewForEachBind),
                                 MetalImageRobustInits(),
                                 ES2_METAL(),
                                 ES3_METAL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalNonRenderTarget);
ANGLE_INSTANTIATE_TEST_COMBINE_3(ImageTestMetalNonRenderTarget,
                                 ImageTestMetalNonRenderTargetPrint,
                                 MetalImageTextureFormats(),
                                 MetalImageInternalFormats(),
                                 testing::ValuesIn(kMetalImageNonRenderTargetUsages),
                                 ES2_METAL(),
                                 ES3_METAL());

// The tests below make YUV EGLImages of the luma plane Metal textures of NV12 IOSurfaces, with
// EGL_TEXTURE_INTERNAL_FORMAT_ANGLE GL_G8_B8R8_2PLANE_420_UNORM_ANGLE, and copy them with
// glCopyTextureCHROMIUM and glCopySubTextureCHROMIUM. The copies must be identical to the copies
// from YUV pbuffers of the same IOSurfaces with the same attributes
// (EGL_ANGLE_iosurface_client_buffer).
namespace
{
// The pixel format of the NV12 IOSurface.
enum class YUVImageSurfaceFormat
{
    // '420v'
    VideoRange,
    // '420f'
    FullRange,
    // '&8v0', the lossless compressed '420v'
    CompressedVideoRange,
    // '&8f0', the lossless compressed '420f'
    CompressedFullRange,
};

enum class YUVImageCopy
{
    // glCopyTextureCHROMIUM.
    CopyTexture,
    // glCopyTextureCHROMIUM with unpackFlipY.
    CopyTextureFlipY,
    // glCopySubTextureCHROMIUM of all of the source.
    CopySubTexture,
    // glCopySubTextureCHROMIUM of a part of the source to an offset in the destination.
    CopySubTextureSubRectangle,
};

constexpr EGLint kYUVImageColorSpaces[] = {EGL_ITU_REC601_EXT, EGL_ITU_REC709_EXT,
                                           EGL_ITU_REC2020_EXT, EGL_SMPTE_240M_ANGLE};
constexpr EGLint kYUVImageRanges[]      = {EGL_YUV_NARROW_RANGE_EXT, EGL_YUV_FULL_RANGE_EXT};
// Every combination of the orientation bits.
constexpr EGLint kYUVImageOrientations[] = {
    0,
    EGL_IOSURFACE_ORIENTATION_INVERT_X_ANGLE,
    EGL_IOSURFACE_ORIENTATION_INVERT_Y_ANGLE,
    EGL_IOSURFACE_ORIENTATION_INVERT_X_ANGLE | EGL_IOSURFACE_ORIENTATION_INVERT_Y_ANGLE,
    EGL_IOSURFACE_ORIENTATION_SWAP_XY_ANGLE,
    EGL_IOSURFACE_ORIENTATION_SWAP_XY_ANGLE | EGL_IOSURFACE_ORIENTATION_INVERT_X_ANGLE,
    EGL_IOSURFACE_ORIENTATION_SWAP_XY_ANGLE | EGL_IOSURFACE_ORIENTATION_INVERT_Y_ANGLE,
    EGL_IOSURFACE_ORIENTATION_SWAP_XY_ANGLE | EGL_IOSURFACE_ORIENTATION_INVERT_X_ANGLE |
        EGL_IOSURFACE_ORIENTATION_INVERT_Y_ANGLE,
};

// Odd sizes, so that the chroma plane is half of the luma plane rounded up.
constexpr int kYUVImageWidth  = 23;
constexpr int kYUVImageHeight = 15;

OSType YUVImageSurfacePixelFormat(YUVImageSurfaceFormat format)
{
    switch (format)
    {
        case YUVImageSurfaceFormat::VideoRange:
            return kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
        case YUVImageSurfaceFormat::FullRange:
            return kCVPixelFormatType_420YpCbCr8BiPlanarFullRange;
        case YUVImageSurfaceFormat::CompressedVideoRange:
            return '&8v0';
        case YUVImageSurfaceFormat::CompressedFullRange:
            return '&8f0';
    }
    return 0;
}

bool IsCompressedYUVImageSurfaceFormat(YUVImageSurfaceFormat format)
{
    return format == YUVImageSurfaceFormat::CompressedVideoRange ||
           format == YUVImageSurfaceFormat::CompressedFullRange;
}

class ScopedIOSurfaceRef : angle::NonCopyable
{
  public:
    explicit ScopedIOSurfaceRef(IOSurfaceRef surface = nullptr) : mSurface(surface) {}
    ~ScopedIOSurfaceRef()
    {
        if (mSurface)
        {
            CFRelease(mSurface);
        }
    }
    IOSurfaceRef get() const { return mSurface; }

  private:
    IOSurfaceRef mSurface;
};

// Creates an IOSurface of the pixel format with CoreVideo, which knows the plane layouts of the
// compressed formats. Returns nullptr if the system doesn't support the pixel format.
IOSurfaceRef CreateYUVImageIOSurface(OSType pixelFormat, int width, int height)
{
    @autoreleasepool
    {
        NSDictionary *attributes = @{
            (__bridge NSString *)kCVPixelBufferIOSurfacePropertiesKey : @{},
            (__bridge NSString *)kCVPixelBufferMetalCompatibilityKey : @YES,
        };
        CVPixelBufferRef pixelBuffer = nullptr;
        if (CVPixelBufferCreate(kCFAllocatorDefault, width, height, pixelFormat,
                                (__bridge CFDictionaryRef)attributes,
                                &pixelBuffer) != kCVReturnSuccess)
        {
            return nullptr;
        }
        IOSurfaceRef surface = CVPixelBufferGetIOSurface(pixelBuffer);
        if (surface)
        {
            CFRetain(surface);
        }
        CVPixelBufferRelease(pixelBuffer);
        return surface;
    }
}

uint8_t YUVImageLumaSample(size_t x, size_t y)
{
    return static_cast<uint8_t>(16 + (x * 37 + y * 23) % 220);
}

std::array<uint8_t, 2> YUVImageChromaSample(size_t x, size_t y)
{
    return {static_cast<uint8_t>(16 + (x * 53 + y * 17) % 225),
            static_cast<uint8_t>(16 + (x * 11 + y * 41) % 225)};
}

// Fills an uncompressed NV12 IOSurface with a different value in each sample.
void FillYUVImageIOSurface(IOSurfaceRef surface)
{
    IOSurfaceLock(surface, 0, nullptr);
    uint8_t *luma          = static_cast<uint8_t *>(IOSurfaceGetBaseAddressOfPlane(surface, 0));
    const size_t lumaPitch = IOSurfaceGetBytesPerRowOfPlane(surface, 0);
    for (size_t y = 0; y < IOSurfaceGetHeightOfPlane(surface, 0); ++y)
    {
        for (size_t x = 0; x < IOSurfaceGetWidthOfPlane(surface, 0); ++x)
        {
            ANGLE_UNSAFE_TODO(luma[y * lumaPitch + x] = YUVImageLumaSample(x, y));
        }
    }
    uint8_t *chroma          = static_cast<uint8_t *>(IOSurfaceGetBaseAddressOfPlane(surface, 1));
    const size_t chromaPitch = IOSurfaceGetBytesPerRowOfPlane(surface, 1);
    for (size_t y = 0; y < IOSurfaceGetHeightOfPlane(surface, 1); ++y)
    {
        for (size_t x = 0; x < IOSurfaceGetWidthOfPlane(surface, 1); ++x)
        {
            const std::array<uint8_t, 2> cbcr = YUVImageChromaSample(x, y);
            ANGLE_UNSAFE_TODO(chroma[y * chromaPitch + 2 * x] = cbcr[0]);
            ANGLE_UNSAFE_TODO(chroma[y * chromaPitch + 2 * x + 1] = cbcr[1]);
        }
    }
    IOSurfaceUnlock(surface, 0, nullptr);
}

ScopedMetalTextureRef CreateYUVImagePlaneTexture(id<MTLDevice> device,
                                                 IOSurfaceRef surface,
                                                 NSUInteger plane,
                                                 MTLTextureUsage usage)
{
    @autoreleasepool
    {
        MTLTextureDescriptor *desc = [MTLTextureDescriptor
            texture2DDescriptorWithPixelFormat:plane == 0 ? MTLPixelFormatR8Unorm
                                                          : MTLPixelFormatRG8Unorm
                                         width:IOSurfaceGetWidthOfPlane(surface, plane)
                                        height:IOSurfaceGetHeightOfPlane(surface, plane)
                                     mipmapped:NO];
        desc.usage                 = usage;
        ScopedMetalTextureRef texture([device newTextureWithDescriptor:desc
                                                             iosurface:surface
                                                                 plane:plane]);
        return texture;
    }
}

// Copies the planes of the uncompressed NV12 IOSurface `source` to `dest` with a Metal blit, which
// compresses them if `dest` is compressed.
void CopyYUVImageIOSurface(id<MTLDevice> device, IOSurfaceRef source, IOSurfaceRef dest)
{
    @autoreleasepool
    {
        ScopedMetalCommandQueueRef commandQueue([device newCommandQueue]);
        id<MTLCommandBuffer> commandBuffer    = [commandQueue commandBuffer];
        id<MTLBlitCommandEncoder> blitEncoder = [commandBuffer blitCommandEncoder];
        for (NSUInteger plane = 0; plane < 2; ++plane)
        {
            ScopedMetalTextureRef sourceTexture =
                CreateYUVImagePlaneTexture(device, source, plane, MTLTextureUsageShaderRead);
            ScopedMetalTextureRef destTexture =
                CreateYUVImagePlaneTexture(device, dest, plane, MTLTextureUsageShaderRead);
            ASSERT_TRUE(sourceTexture && destTexture);
            [blitEncoder copyFromTexture:sourceTexture toTexture:destTexture];
        }
        [blitEncoder endEncoding];
        [commandBuffer commit];
        [commandBuffer waitUntilCompleted];
    }
}

std::vector<EGLint> YUVImageAttributes(EGLint colorSpace, EGLint range, EGLint orientation)
{
    return {EGL_TEXTURE_INTERNAL_FORMAT_ANGLE,
            GL_G8_B8R8_2PLANE_420_UNORM_ANGLE,
            EGL_YUV_COLOR_SPACE_HINT_EXT,
            colorSpace,
            EGL_SAMPLE_RANGE_HINT_EXT,
            range,
            EGL_IOSURFACE_ORIENTATION_ANGLE,
            orientation,
            EGL_NONE};
}

// Creates the YUV pbuffer of the NV12 IOSurface that is equivalent to the YUV image with the same
// attributes.
EGLSurface CreateYUVImageReferencePbuffer(EGLDisplay display,
                                          EGLConfig config,
                                          IOSurfaceRef surface,
                                          EGLint colorSpace,
                                          EGLint range,
                                          EGLint orientation)
{
    EGLint width  = static_cast<EGLint>(IOSurfaceGetWidthOfPlane(surface, 0));
    EGLint height = static_cast<EGLint>(IOSurfaceGetHeightOfPlane(surface, 0));
    if ((orientation & EGL_IOSURFACE_ORIENTATION_SWAP_XY_ANGLE) != 0)
    {
        std::swap(width, height);
    }
    const EGLint attribs[] = {
        EGL_WIDTH,
        width,
        EGL_HEIGHT,
        height,
        EGL_IOSURFACE_PLANE_ANGLE,
        0,
        EGL_TEXTURE_TARGET,
        EGL_TEXTURE_2D,
        EGL_TEXTURE_INTERNAL_FORMAT_ANGLE,
        GL_G8_B8R8_2PLANE_420_UNORM_ANGLE,
        EGL_TEXTURE_TYPE_ANGLE,
        GL_UNSIGNED_BYTE,
        EGL_TEXTURE_FORMAT,
        EGL_TEXTURE_RGBA,
        EGL_YUV_COLOR_SPACE_HINT_EXT,
        colorSpace,
        EGL_SAMPLE_RANGE_HINT_EXT,
        range,
        EGL_IOSURFACE_ORIENTATION_ANGLE,
        orientation,
        EGL_NONE,
    };
    return eglCreatePbufferFromClientBuffer(display, EGL_IOSURFACE_ANGLE, surface, config, attribs);
}

const char *YUVImageColorSpaceName(EGLint colorSpace)
{
    switch (colorSpace)
    {
        case EGL_ITU_REC601_EXT:
            return "_BT601";
        case EGL_ITU_REC709_EXT:
            return "_BT709";
        case EGL_ITU_REC2020_EXT:
            return "_BT2020";
        case EGL_SMPTE_240M_ANGLE:
            return "_SMPTE240M";
    }
    return "_Unknown";
}

std::string YUVImageOrientationName(EGLint orientation)
{
    if (orientation == 0)
    {
        return "_Identity";
    }
    std::string name = "_";
    if ((orientation & EGL_IOSURFACE_ORIENTATION_INVERT_X_ANGLE) != 0)
    {
        name += "InvertX";
    }
    if ((orientation & EGL_IOSURFACE_ORIENTATION_INVERT_Y_ANGLE) != 0)
    {
        name += "InvertY";
    }
    if ((orientation & EGL_IOSURFACE_ORIENTATION_SWAP_XY_ANGLE) != 0)
    {
        name += "SwapXY";
    }
    return name;
}

using ImageTestMetalYUVParams = std::tuple<PlatformParameters,
                                           YUVImageSurfaceFormat,
                                           EGLint,
                                           EGLint,
                                           EGLint,
                                           YUVImageCopy,
                                           MetalImageRobustInit>;

std::string ImageTestMetalYUVPrint(const ::testing::TestParamInfo<ImageTestMetalYUVParams> &info)
{
    std::stringstream ss;
    ss << std::get<0>(info.param);
    switch (std::get<1>(info.param))
    {
        case YUVImageSurfaceFormat::VideoRange:
            ss << "_420v";
            break;
        case YUVImageSurfaceFormat::FullRange:
            ss << "_420f";
            break;
        case YUVImageSurfaceFormat::CompressedVideoRange:
            ss << "_Compressed420v";
            break;
        case YUVImageSurfaceFormat::CompressedFullRange:
            ss << "_Compressed420f";
            break;
    }
    ss << YUVImageColorSpaceName(std::get<2>(info.param));
    ss << (std::get<3>(info.param) == EGL_YUV_FULL_RANGE_EXT ? "_FullRangeHint"
                                                             : "_NarrowRangeHint");
    ss << YUVImageOrientationName(std::get<4>(info.param));
    switch (std::get<5>(info.param))
    {
        case YUVImageCopy::CopyTexture:
            ss << "_CopyTexture";
            break;
        case YUVImageCopy::CopyTextureFlipY:
            ss << "_CopyTextureFlipY";
            break;
        case YUVImageCopy::CopySubTexture:
            ss << "_CopySubTexture";
            break;
        case YUVImageCopy::CopySubTextureSubRectangle:
            ss << "_CopySubTextureSubRectangle";
            break;
    }
    PrintMetalImageRobustInit(ss, std::get<6>(info.param));
    return ss.str();
}

struct YUVImageSize
{
    int width;
    int height;
};

// A color that no copy writes, for the parts of the destination outside of the copy.
constexpr GLColor kYUVImageDestinationColor(0x10, 0x20, 0x30, 0x40);

// Common functionality of the YUV image tests.
class ImageTestMetalYUVBase
{
  protected:
    static bool IsSupported(EGLDisplay display)
    {
        return IsGLExtensionEnabled(kOESExt) && IsEGLDisplayExtensionEnabled(display, kBaseExt) &&
               HasImageNativeMetalTextureExt(display) &&
               IsEGLDisplayExtensionEnabled(display, "EGL_ANGLE_iosurface_client_buffer") &&
               IsGLExtensionEnabled("GL_CHROMIUM_copy_texture");
    }

    // Creates an NV12 IOSurface of the format filled with FillYUVImageIOSurface(). Returns nullptr
    // if the system doesn't support the format.
    static IOSurfaceRef CreateFilledSurface(id<MTLDevice> device,
                                            YUVImageSurfaceFormat format,
                                            int width,
                                            int height)
    {
        IOSurfaceRef surface =
            CreateYUVImageIOSurface(YUVImageSurfacePixelFormat(format), width, height);
        if (!surface)
        {
            return nullptr;
        }
        if (!IsCompressedYUVImageSurfaceFormat(format))
        {
            FillYUVImageIOSurface(surface);
            return surface;
        }
        ScopedIOSurfaceRef uncompressed(CreateYUVImageIOSurface(
            kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, width, height));
        EXPECT_NE(uncompressed.get(), nullptr);
        if (!uncompressed.get())
        {
            CFRelease(surface);
            return nullptr;
        }
        FillYUVImageIOSurface(uncompressed.get());
        CopyYUVImageIOSurface(device, uncompressed.get(), surface);
        return surface;
    }

    // Creates the YUV image of the luma plane texture of `surface`.
    static EGLImageKHR CreateImage(EGLDisplay display,
                                   id<MTLTexture> luma,
                                   const std::vector<EGLint> &attribs)
    {
        return eglCreateImageKHR(display, EGL_NO_CONTEXT, EGL_METAL_TEXTURE_ANGLE,
                                 reinterpret_cast<EGLClientBuffer>(luma), attribs.data());
    }

    // Copies `source` with `copy` to a new texture of the size of `destSize`, and reads all of it.
    static std::vector<GLColor> CopyAndRead(GLuint source,
                                            YUVImageCopy copy,
                                            const YUVImageSize &sourceSize,
                                            const YUVImageSize &destSize)
    {
        GLTexture dest;
        glBindTexture(GL_TEXTURE_2D, dest);
        const std::vector<GLColor> destColors(destSize.width * destSize.height,
                                              kYUVImageDestinationColor);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, destSize.width, destSize.height, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, destColors.data());
        switch (copy)
        {
            case YUVImageCopy::CopyTexture:
            case YUVImageCopy::CopyTextureFlipY:
                glCopyTextureCHROMIUM(source, 0, GL_TEXTURE_2D, dest, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                                      copy == YUVImageCopy::CopyTextureFlipY, GL_FALSE, GL_FALSE);
                break;
            case YUVImageCopy::CopySubTexture:
                glCopySubTextureCHROMIUM(source, 0, GL_TEXTURE_2D, dest, 0, 0, 0, 0, 0,
                                         sourceSize.width, sourceSize.height, GL_FALSE, GL_FALSE,
                                         GL_FALSE);
                break;
            case YUVImageCopy::CopySubTextureSubRectangle:
                glCopySubTextureCHROMIUM(source, 0, GL_TEXTURE_2D, dest, 0, 1, 2, 3, 1,
                                         sourceSize.width - 5, sourceSize.height - 4, GL_FALSE,
                                         GL_FALSE, GL_FALSE);
                break;
        }
        EXPECT_GL_NO_ERROR();

        GLFramebuffer framebuffer;
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dest, 0);
        EXPECT_GL_FRAMEBUFFER_COMPLETE(GL_FRAMEBUFFER);
        std::vector<GLColor> pixels(destSize.width * destSize.height);
        glReadPixels(0, 0, destSize.width, destSize.height, GL_RGBA, GL_UNSIGNED_BYTE,
                     pixels.data());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        EXPECT_GL_NO_ERROR();
        return pixels;
    }

    // Expects the two copies to be identical.
    static void ExpectEqualCopies(const std::vector<GLColor> &expected,
                                  const std::vector<GLColor> &actual,
                                  int width)
    {
        ASSERT_EQ(expected.size(), actual.size());
        size_t mismatches = 0;
        for (size_t i = 0; i < expected.size(); ++i)
        {
            if (expected[i] != actual[i] && ++mismatches <= 8)
            {
                ADD_FAILURE() << "at " << i % width << ", " << i / width << ": pbuffer copy "
                              << expected[i] << ", image copy " << actual[i];
            }
        }
        EXPECT_EQ(0u, mismatches);
    }
};

class ImageTestMetalYUV : public ANGLETest<ImageTestMetalYUVParams>, public ImageTestMetalYUVBase
{
  protected:
    ImageTestMetalYUV()
    {
        setWindowWidth(64);
        setWindowHeight(64);
        setConfigRedBits(8);
        setConfigGreenBits(8);
        setConfigBlueBits(8);
        setConfigAlphaBits(8);
        setRobustResourceInit(std::get<6>(GetParam()) == MetalImageRobustInit::Enabled);
    }
};

}  // anonymous namespace

// Tests that glCopyTextureCHROMIUM and glCopySubTextureCHROMIUM from a target texture of a YUV
// EGLImage of a Metal texture convert and orient the image exactly as they do from a YUV pbuffer
// of the same IOSurface with the same attributes.
TEST_P(ImageTestMetalYUV, CopyMatchesPbuffer)
{
    EGLWindow *window  = getEGLWindow();
    EGLDisplay display = window->getDisplay();
    ANGLE_SKIP_TEST_IF(!IsSupported(display));

    const YUVImageSurfaceFormat format = std::get<1>(GetParam());
    const EGLint colorSpace            = std::get<2>(GetParam());
    const EGLint range                 = std::get<3>(GetParam());
    const EGLint orientation           = std::get<4>(GetParam());
    const YUVImageCopy copy            = std::get<5>(GetParam());

    id<MTLDevice> device = GetMtlDevice(display);
    ScopedIOSurfaceRef surface(
        CreateFilledSurface(device, format, kYUVImageWidth, kYUVImageHeight));
    ANGLE_SKIP_TEST_IF(!surface.get() && IsCompressedYUVImageSurfaceFormat(format));
    ASSERT_NE(surface.get(), nullptr);

    YUVImageSize orientedSize{kYUVImageWidth, kYUVImageHeight};
    if ((orientation & EGL_IOSURFACE_ORIENTATION_SWAP_XY_ANGLE) != 0)
    {
        std::swap(orientedSize.width, orientedSize.height);
    }

    // The copy from the pbuffer.
    EGLSurface pbuffer = CreateYUVImageReferencePbuffer(display, window->getConfig(), surface.get(),
                                                        colorSpace, range, orientation);
    ASSERT_EGL_SUCCESS();
    ASSERT_NE(pbuffer, EGL_NO_SURFACE);
    std::vector<GLColor> expected;
    {
        GLTexture source;
        glBindTexture(GL_TEXTURE_2D, source);
        ASSERT_EGL_TRUE(eglBindTexImage(display, pbuffer, EGL_BACK_BUFFER));
        expected = CopyAndRead(source, copy, orientedSize, orientedSize);
        EXPECT_EGL_TRUE(eglReleaseTexImage(display, pbuffer, EGL_BACK_BUFFER));
    }
    EXPECT_EGL_TRUE(eglDestroySurface(display, pbuffer));

    // The copy from the image.
    ScopedMetalTextureRef luma =
        CreateYUVImagePlaneTexture(device, surface.get(), 0, MTLTextureUsageShaderRead);
    ASSERT_TRUE(luma);
    EGLImageKHR image =
        CreateImage(display, luma, YUVImageAttributes(colorSpace, range, orientation));
    ASSERT_EGL_SUCCESS();
    ASSERT_NE(image, EGL_NO_IMAGE_KHR);
    std::vector<GLColor> actual;
    {
        GLTexture source;
        glBindTexture(GL_TEXTURE_2D, source);
        glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
        ASSERT_GL_NO_ERROR();
        actual = CopyAndRead(source, copy, orientedSize, orientedSize);
    }
    EXPECT_EGL_TRUE(eglDestroyImageKHR(display, image));

    ExpectEqualCopies(expected, actual, orientedSize.width);

    // The copy converted the samples: the pixels differ, and the copied pixels are opaque. All
    // copies write the pixel (4, 3).
    const size_t copied = 3 * orientedSize.width + 4;
    EXPECT_NE(actual[copied], actual[copied + 1]);
    EXPECT_EQ(255, actual[copied].A);
}

namespace
{
class ImageTestMetalYUVValidation : public ImageTestMetal, public ImageTestMetalYUVBase
{
  protected:
    void testSetUp() override
    {
        ImageTestMetal::testSetUp();
        mDisplay = getEGLWindow()->getDisplay();
        if (!IsSupported(mDisplay))
        {
            return;
        }
        mDevice = GetMtlDevice(mDisplay);
        mSurface.reset(CreateFilledSurface(mDevice, YUVImageSurfaceFormat::VideoRange,
                                           kYUVImageWidth, kYUVImageHeight));
        mLuma = CreateYUVImagePlaneTexture(mDevice, mSurface.get(), 0, MTLTextureUsageShaderRead);
    }

    // Expects eglCreateImageKHR of `buffer` with `attribs` to fail with `error`.
    void expectCreateImageError(id<MTLTexture> buffer,
                                const std::vector<EGLint> &attribs,
                                EGLint error)
    {
        EGLImageKHR image = CreateImage(mDisplay, buffer, attribs);
        EXPECT_EQ(image, EGL_NO_IMAGE_KHR);
        EXPECT_EGL_ERROR(error);
        if (image != EGL_NO_IMAGE_KHR)
        {
            eglDestroyImageKHR(mDisplay, image);
        }
    }

    // Draws a quad that samples the texture bound to GL_TEXTURE_2D with the filter, and expects
    // the result of sampling an incomplete texture.
    void expectSamplingIncomplete(GLenum filter)
    {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        ANGLE_GL_PROGRAM(program, essl1_shaders::vs::Texture2D(), essl1_shaders::fs::Texture2D());
        glUseProgram(program);
        glUniform1i(glGetUniformLocation(program, essl1_shaders::Texture2DUniform()), 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(1, 1, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        drawQuad(program, essl1_shaders::PositionAttrib(), 0.5f);
        EXPECT_GL_NO_ERROR();
        EXPECT_PIXEL_COLOR_EQ(getWindowWidth() / 2, getWindowHeight() / 2, GLColor::black);
    }

    struct SurfaceDeleter
    {
        void operator()(IOSurfaceRef surface) const { CFRelease(surface); }
    };

    EGLDisplay mDisplay   = EGL_NO_DISPLAY;
    id<MTLDevice> mDevice = nil;
    std::unique_ptr<std::remove_pointer_t<IOSurfaceRef>, SurfaceDeleter> mSurface;
    ScopedMetalTextureRef mLuma;
};
}  // anonymous namespace

// Tests the errors of eglCreateImageKHR for YUV images of Metal textures and for the YUV
// attributes.
TEST_P(ImageTestMetalYUVValidation, InvalidAttributes)
{
    ANGLE_SKIP_TEST_IF(!IsSupported(mDisplay));
    ASSERT_TRUE(mLuma);

    // Invalid values of the hints and of the orientation.
    expectCreateImageError(mLuma,
                           YUVImageAttributes(EGL_YUV_FULL_RANGE_EXT, EGL_YUV_NARROW_RANGE_EXT, 0),
                           EGL_BAD_ATTRIBUTE);
    expectCreateImageError(mLuma, YUVImageAttributes(EGL_ITU_REC601_EXT, EGL_ITU_REC601_EXT, 0),
                           EGL_BAD_ATTRIBUTE);
    expectCreateImageError(mLuma,
                           YUVImageAttributes(EGL_ITU_REC601_EXT, EGL_YUV_NARROW_RANGE_EXT, 8),
                           EGL_BAD_ATTRIBUTE);

    // The hints and the orientation need the YUV internal format.
    ScopedMetalTextureRef rgba = CreateMetalTexture2D(mDevice, 4, 4, MTLPixelFormatRGBA8Unorm, 0);
    expectCreateImageError(rgba, {EGL_YUV_COLOR_SPACE_HINT_EXT, EGL_ITU_REC709_EXT, EGL_NONE},
                           EGL_BAD_ATTRIBUTE);
    expectCreateImageError(rgba, {EGL_SAMPLE_RANGE_HINT_EXT, EGL_YUV_FULL_RANGE_EXT, EGL_NONE},
                           EGL_BAD_ATTRIBUTE);
    expectCreateImageError(
        rgba, {EGL_IOSURFACE_ORIENTATION_ANGLE, EGL_IOSURFACE_ORIENTATION_INVERT_Y_ANGLE, EGL_NONE},
        EGL_BAD_ATTRIBUTE);
    EGLImageKHR image = CreateImage(mDisplay, rgba, {EGL_IOSURFACE_ORIENTATION_ANGLE, 0, EGL_NONE});
    EXPECT_EGL_SUCCESS();
    EXPECT_NE(image, EGL_NO_IMAGE_KHR);
    eglDestroyImageKHR(mDisplay, image);

    // The chroma siting hints are not supported.
    std::vector<EGLint> sitingAttribs = {
        EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_G8_B8R8_2PLANE_420_UNORM_ANGLE,
        EGL_YUV_CHROMA_HORIZONTAL_SITING_HINT_EXT, EGL_YUV_CHROMA_SITING_0_EXT, EGL_NONE};
    expectCreateImageError(mLuma, sitingAttribs, EGL_BAD_PARAMETER);

    // An array slice other than 0.
    std::vector<EGLint> sliceAttribs = {EGL_TEXTURE_INTERNAL_FORMAT_ANGLE,
                                        GL_G8_B8R8_2PLANE_420_UNORM_ANGLE,
                                        EGL_METAL_TEXTURE_ARRAY_SLICE_ANGLE, 1, EGL_NONE};
    expectCreateImageError(mLuma, sliceAttribs, EGL_BAD_ATTRIBUTE);

    const std::vector<EGLint> yuvAttribs =
        YUVImageAttributes(EGL_ITU_REC601_EXT, EGL_YUV_NARROW_RANGE_EXT, 0);

    // <buffer> is not an R8Unorm texture.
    expectCreateImageError(rgba, yuvAttribs, EGL_BAD_PARAMETER);
    ScopedMetalTextureRef chroma =
        CreateYUVImagePlaneTexture(mDevice, mSurface.get(), 1, MTLTextureUsageShaderRead);
    ASSERT_TRUE(chroma);
    expectCreateImageError(chroma, yuvAttribs, EGL_BAD_PARAMETER);

    // <buffer> is not a texture of an IOSurface.
    ScopedMetalTextureRef r8 =
        CreateMetalTexture2D(mDevice, kYUVImageWidth, kYUVImageHeight, MTLPixelFormatR8Unorm, 0);
    expectCreateImageError(r8, yuvAttribs, EGL_BAD_PARAMETER);

    // <buffer> is a texture of an IOSurface with one plane.
    ScopedIOSurfaceRef onePlane(
        CreateYUVImageIOSurface(kCVPixelFormatType_OneComponent8, kYUVImageWidth, kYUVImageHeight));
    ASSERT_NE(onePlane.get(), nullptr);
    ScopedMetalTextureRef onePlaneTexture =
        CreateYUVImagePlaneTexture(mDevice, onePlane.get(), 0, MTLTextureUsageShaderRead);
    ASSERT_TRUE(onePlaneTexture);
    expectCreateImageError(onePlaneTexture, yuvAttribs, EGL_BAD_PARAMETER);

    // <buffer> is smaller than the luma plane.
    @autoreleasepool
    {
        MTLTextureDescriptor *desc =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                               width:kYUVImageWidth - 1
                                                              height:kYUVImageHeight
                                                           mipmapped:NO];
        desc.usage = MTLTextureUsageShaderRead;
        ScopedMetalTextureRef smaller([mDevice newTextureWithDescriptor:desc
                                                              iosurface:mSurface.get()
                                                                  plane:0]);
        if (smaller)
        {
            expectCreateImageError(smaller, yuvAttribs, EGL_BAD_PARAMETER);
        }
    }

    // <buffer> can't be sampled.
    ScopedMetalTextureRef renderOnly =
        CreateYUVImagePlaneTexture(mDevice, mSurface.get(), 0, MTLTextureUsageRenderTarget);
    ASSERT_TRUE(renderOnly);
    expectCreateImageError(renderOnly, yuvAttribs, EGL_BAD_PARAMETER);

    // MTLTextureUsageRenderTarget is not needed, and is allowed.
    ScopedMetalTextureRef renderable = CreateYUVImagePlaneTexture(
        mDevice, mSurface.get(), 0, MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget);
    ASSERT_TRUE(renderable);
    image = CreateImage(mDisplay, renderable, yuvAttribs);
    EXPECT_EGL_SUCCESS();
    EXPECT_NE(image, EGL_NO_IMAGE_KHR);
    eglDestroyImageKHR(mDisplay, image);

    // The hints and the orientation have defaults.
    image = CreateImage(
        mDisplay, mLuma,
        {EGL_TEXTURE_INTERNAL_FORMAT_ANGLE, GL_G8_B8R8_2PLANE_420_UNORM_ANGLE, EGL_NONE});
    EXPECT_EGL_SUCCESS();
    EXPECT_NE(image, EGL_NO_IMAGE_KHR);
    eglDestroyImageKHR(mDisplay, image);
}

// Tests that a YUV image of a Metal texture is only a copy source: it is not renderable, a
// framebuffer with its texture is incomplete, sampling its texture returns the result of an
// incomplete texture, and the uploads and copies into it fail.
TEST_P(ImageTestMetalYUVValidation, OnlyCopySource)
{
    ANGLE_SKIP_TEST_IF(!IsSupported(mDisplay));
    ASSERT_TRUE(mLuma);

    EGLImageKHR image = CreateImage(
        mDisplay, mLuma, YUVImageAttributes(EGL_ITU_REC601_EXT, EGL_YUV_NARROW_RANGE_EXT, 0));
    ASSERT_EGL_SUCCESS();
    ASSERT_NE(image, EGL_NO_IMAGE_KHR);

    GLRenderbuffer renderbuffer;
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
    glEGLImageTargetRenderbufferStorageOES(GL_RENDERBUFFER, image);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
    ASSERT_GL_NO_ERROR();

    GLFramebuffer framebuffer;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    EXPECT_GLENUM_NE(GL_FRAMEBUFFER_COMPLETE, glCheckFramebufferStatus(GL_FRAMEBUFFER));
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    expectSamplingIncomplete(GL_NEAREST);
    expectSamplingIncomplete(GL_LINEAR);

    const std::vector<GLColor> colors(4, GLColor::red);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, colors.data());
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 2, 2);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);
    glGenerateMipmap(GL_TEXTURE_2D);
    EXPECT_GL_ERROR(GL_INVALID_OPERATION);

    // The copy reads the oriented image, which has the size of the luma plane.
    GLTexture dest;
    glBindTexture(GL_TEXTURE_2D, dest);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kYUVImageWidth, kYUVImageHeight, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glCopySubTextureCHROMIUM(texture, 0, GL_TEXTURE_2D, dest, 0, 0, 0, 1, 0, kYUVImageWidth,
                             kYUVImageHeight, GL_FALSE, GL_FALSE, GL_FALSE);
    EXPECT_GL_ERROR(GL_INVALID_VALUE);
    glCopySubTextureCHROMIUM(texture, 0, GL_TEXTURE_2D, dest, 0, 0, 0, 0, 0, kYUVImageWidth,
                             kYUVImageHeight, GL_FALSE, GL_FALSE, GL_FALSE);
    EXPECT_GL_NO_ERROR();

    eglDestroyImageKHR(mDisplay, image);
}

// Tests that sampling a texture bound to a YUV pbuffer returns the result of an incomplete
// texture, as for a YUV image.
TEST_P(ImageTestMetalYUVValidation, PbufferSamplingIsIncomplete)
{
    ANGLE_SKIP_TEST_IF(!IsSupported(mDisplay));
    ASSERT_NE(mSurface.get(), nullptr);

    EGLSurface pbuffer =
        CreateYUVImageReferencePbuffer(mDisplay, getEGLWindow()->getConfig(), mSurface.get(),
                                       EGL_ITU_REC601_EXT, EGL_YUV_NARROW_RANGE_EXT, 0);
    ASSERT_EGL_SUCCESS();
    ASSERT_NE(pbuffer, EGL_NO_SURFACE);
    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    ASSERT_EGL_TRUE(eglBindTexImage(mDisplay, pbuffer, EGL_BACK_BUFFER));

    expectSamplingIncomplete(GL_NEAREST);
    expectSamplingIncomplete(GL_LINEAR);

    EXPECT_EGL_TRUE(eglReleaseTexImage(mDisplay, pbuffer, EGL_BACK_BUFFER));
    EXPECT_EGL_TRUE(eglDestroySurface(mDisplay, pbuffer));
}

// Tests that a target texture of a YUV image is an ordinary texture after it is respecified, and
// that it copies the YUV image again after it is bound to it again, also after the image is
// destroyed.
TEST_P(ImageTestMetalYUVValidation, RespecifyAndRebindTarget)
{
    ANGLE_SKIP_TEST_IF(!IsSupported(mDisplay));
    ASSERT_TRUE(mLuma);

    const YUVImageSize size{kYUVImageWidth, kYUVImageHeight};
    EGLImageKHR image = CreateImage(
        mDisplay, mLuma, YUVImageAttributes(EGL_ITU_REC709_EXT, EGL_YUV_FULL_RANGE_EXT, 0));
    ASSERT_EGL_SUCCESS();
    ASSERT_NE(image, EGL_NO_IMAGE_KHR);

    GLTexture texture;
    glBindTexture(GL_TEXTURE_2D, texture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
    ASSERT_GL_NO_ERROR();
    const std::vector<GLColor> yuvCopy =
        CopyAndRead(texture, YUVImageCopy::CopyTexture, size, size);

    // Respecified: copies its own contents.
    const std::vector<GLColor> green(size.width * size.height, GLColor::green);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, size.width, size.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 green.data());
    ExpectEqualCopies(green, CopyAndRead(texture, YUVImageCopy::CopyTexture, size, size),
                      size.width);

    // Bound to the image again, then the image is destroyed: copies the image.
    glBindTexture(GL_TEXTURE_2D, texture);
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
    ASSERT_GL_NO_ERROR();
    eglDestroyImageKHR(mDisplay, image);
    ExpectEqualCopies(yuvCopy, CopyAndRead(texture, YUVImageCopy::CopyTexture, size, size),
                      size.width);
}

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalYUV);
ANGLE_INSTANTIATE_TEST_COMBINE_6(ImageTestMetalYUV,
                                 ImageTestMetalYUVPrint,
                                 testing::Values(YUVImageSurfaceFormat::VideoRange,
                                                 YUVImageSurfaceFormat::FullRange,
                                                 YUVImageSurfaceFormat::CompressedVideoRange,
                                                 YUVImageSurfaceFormat::CompressedFullRange),
                                 testing::ValuesIn(kYUVImageColorSpaces),
                                 testing::ValuesIn(kYUVImageRanges),
                                 testing::ValuesIn(kYUVImageOrientations),
                                 testing::Values(YUVImageCopy::CopyTexture,
                                                 YUVImageCopy::CopyTextureFlipY,
                                                 YUVImageCopy::CopySubTexture,
                                                 YUVImageCopy::CopySubTextureSubRectangle),
                                 MetalImageRobustInits(),
                                 ES2_METAL(),
                                 ES3_METAL());

GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalYUVValidation);
ANGLE_INSTANTIATE_TEST(ImageTestMetalYUVValidation, ES2_METAL(), ES3_METAL());

// Use this to select which configurations (e.g. which renderer, which GLES major version) these
// tests should be run against.
ANGLE_INSTANTIATE_TEST(ImageTestMetal, ES2_METAL(), ES3_METAL());
ANGLE_INSTANTIATE_TEST(ImageClearTestMetal, ES2_METAL(), ES3_METAL());
ANGLE_INSTANTIATE_TEST_COMBINE_3(ImageTestMetalRobustInit,
                                 ImageTestMetalRobustInitPrint,
                                 testing::Values(ImageTarget::Texture, ImageTarget::Renderbuffer),
                                 testing::Values(ImageTargetRelease::Rebind,
                                                 ImageTargetRelease::Respecify,
                                                 ImageTargetRelease::Delete,
                                                 ImageTargetRelease::None),
                                 testing::Values(ImageTargetUse::Draw,
                                                 ImageTargetUse::DrawThenInvalidate),
                                 ES2_METAL(),
                                 ES3_METAL());
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetal);
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageClearTestMetal);
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(ImageTestMetalRobustInit);
}  // namespace angle
