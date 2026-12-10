//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// SurfaceWgpu.cpp:
//    Implements the class methods for SurfaceWgpu.
//

#include "libANGLE/renderer/wgpu/SurfaceWgpu.h"
#include "common/unsafe_buffers.h"

#include "common/debug.h"

#include "libANGLE/Display.h"
#include "libANGLE/Surface.h"
#include "libANGLE/renderer/wgpu/DisplayWgpu.h"
#include "libANGLE/renderer/wgpu/FramebufferWgpu.h"

namespace rx
{

constexpr WGPUTextureUsage kSurfaceTextureUsage =
    WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc |
    WGPUTextureUsage_CopyDst;

namespace
{
constexpr angle::SubjectIndex kColorImageSubjectIndex        = 0;
constexpr angle::SubjectIndex kDepthStencilImageSubjectIndex = 1;
}  // namespace

SurfaceWgpu::SurfaceWgpu(const egl::SurfaceState &surfaceState)
    : SurfaceImpl(surfaceState),
      mColorImageObserverBinding(this, kColorImageSubjectIndex),
      mDepthStencilImageObserverBinding(this, kDepthStencilImageSubjectIndex)
{}

SurfaceWgpu::~SurfaceWgpu() {}

void SurfaceWgpu::onSubjectStateChange(angle::SubjectIndex index, angle::SubjectMessage message)
{
    ASSERT(message == angle::SubjectMessage::SubjectChanged);
    onStateChange(message);
}

void SurfaceWgpu::observeAttachmentImages(AttachmentImage *colorAttachment,
                                          AttachmentImage *depthStencilAttachment)
{
    mColorImageObserverBinding.bind(&colorAttachment->texture);
    mDepthStencilImageObserverBinding.bind(&depthStencilAttachment->texture);
}

uint32_t SurfaceWgpu::getSampleCount() const
{
    // WebGPU multisamples only with 4 samples, which the multisampled configs have
    // (DisplayWgpu::generateConfigs()).
    const egl::Config *config = mState.config;
    ASSERT(config->sampleBuffers == 0 || config->samples == 4);
    return config->sampleBuffers > 0 ? 4 : 1;
}

angle::Result SurfaceWgpu::createDepthStencilAttachment(const egl::Display *display,
                                                        uint32_t width,
                                                        uint32_t height,
                                                        const webgpu::Format &webgpuFormat,
                                                        uint32_t sampleCount,
                                                        webgpu::DeviceHandle device,
                                                        AttachmentImage *outDepthStencilAttachment)
{
    const DisplayWgpu *displayWgpu = webgpu::GetImpl(display);
    const DawnProcTable *wgpu      = displayWgpu->getProcs();

    WGPUTextureDescriptor desc = outDepthStencilAttachment->texture.createTextureDescriptor(
        kSurfaceTextureUsage, WGPUTextureDimension_2D, {width, height, 1},
        webgpuFormat.getActualWgpuTextureFormat(), 1, sampleCount);

    constexpr uint32_t level = 0;
    constexpr uint32_t layer = 0;

    ANGLE_TRY(outDepthStencilAttachment->texture.initImage(wgpu, webgpuFormat.getIntendedFormatID(),
                                                           webgpuFormat.getActualImageFormatID(),
                                                           device, gl::LevelIndex(level), desc));

    webgpu::TextureViewHandle view;
    ANGLE_TRY(outDepthStencilAttachment->texture.createTextureViewSingleLevel(
        gl::LevelIndex(level), layer, view, WGPUTextureAspect_All, WGPUTextureFormat_Undefined));
    outDepthStencilAttachment->renderTarget.set(
        &outDepthStencilAttachment->texture, view, webgpu::LevelIndex(level), layer,
        outDepthStencilAttachment->texture.toWgpuTextureFormat());
    return angle::Result::Continue;
}

angle::Result SurfaceWgpu::createMultisampledColorAttachment(const egl::Display *display,
                                                             uint32_t width,
                                                             uint32_t height,
                                                             const webgpu::Format &webgpuFormat,
                                                             AttachmentImage *resolveAttachment,
                                                             AttachmentImage *outColorAttachment)
{
    DisplayWgpu *displayWgpu  = webgpu::GetImpl(display);
    const DawnProcTable *wgpu = displayWgpu->getProcs();

    // The multisampled color buffer is resolved with a render pass, so it has the format of the
    // single-sampled one (UtilsWgpu::resolveColor()).
    WGPUTextureDescriptor desc = outColorAttachment->texture.createTextureDescriptor(
        kSurfaceTextureUsage, WGPUTextureDimension_2D, {width, height, 1},
        webgpuFormat.getActualWgpuTextureFormat(), 1, getSampleCount());

    constexpr uint32_t level = 0;
    constexpr uint32_t layer = 0;

    ANGLE_TRY(outColorAttachment->texture.initImage(
        wgpu, webgpuFormat.getIntendedFormatID(), webgpuFormat.getActualImageFormatID(),
        displayWgpu->getDevice(), gl::LevelIndex(level), desc));

    webgpu::TextureViewHandle view;
    ANGLE_TRY(outColorAttachment->texture.createTextureViewSingleLevel(
        gl::LevelIndex(level), layer, view, WGPUTextureAspect_All, WGPUTextureFormat_Undefined));
    outColorAttachment->renderTarget.set(&outColorAttachment->texture, view,
                                         webgpu::LevelIndex(level), layer,
                                         outColorAttachment->texture.toWgpuTextureFormat());
    outColorAttachment->renderTarget.setResolveTarget(&resolveAttachment->renderTarget);
    StageAttachmentInitialization(outColorAttachment, webgpu::ImageHelper::Storage::New);
    return angle::Result::Continue;
}

// static
void SurfaceWgpu::StageAttachmentInitialization(AttachmentImage *attachment,
                                                webgpu::ImageHelper::Storage storage)
{
    webgpu::ImageHelper &image = attachment->texture;
    ASSERT(image.isInitialized());

    const WGPUExtent3D size = image.getSize();
    image.removeStagedUpdates(gl::LevelIndex(0));
    image.stageRobustResourceClear(gl::ImageIndex::Make2D(0),
                                   gl::Extents(size.width, size.height, 1),
                                   angle::Format::Get(image.getIntendedFormatID()),
                                   angle::Format::Get(image.getActualFormatID()), storage);
}

OffscreenSurfaceWgpu::OffscreenSurfaceWgpu(const egl::SurfaceState &surfaceState,
                                           EGLenum clientBufferType,
                                           EGLClientBuffer clientBuffer)
    : SurfaceWgpu(surfaceState),
      mWidth(surfaceState.attributes.getAsInt(EGL_WIDTH, 0)),
      mHeight(surfaceState.attributes.getAsInt(EGL_HEIGHT, 0)),
      mClientBufferType(clientBufferType),
      mClientBuffer(clientBuffer)
{
    // The framebuffers of the surface draw into the multisampled color buffer if there is one.
    observeAttachmentImages(
        getSampleCount() > 1 ? &mMultisampledColorAttachment : &mColorAttachment,
        &mDepthStencilAttachment);
}

OffscreenSurfaceWgpu::~OffscreenSurfaceWgpu() {}

egl::Error OffscreenSurfaceWgpu::initialize(const egl::ThreadSafeDisplay *display)
{
    return angle::ResultToEGL(initializeImpl(static_cast<const egl::Display *>(display)));
}

egl::Error OffscreenSurfaceWgpu::swap(const gl::Context *context, SurfaceSwapFeedback *feedback)
{
    UNREACHABLE();
    return egl::NoError();
}

egl::Error OffscreenSurfaceWgpu::bindTexImage(const gl::Context *context,
                                              gl::Texture *texture,
                                              EGLint buffer)
{
    UNIMPLEMENTED();
    return egl::NoError();
}

egl::Error OffscreenSurfaceWgpu::releaseTexImage(const gl::Context *context, EGLint buffer)
{
    UNIMPLEMENTED();
    return egl::NoError();
}

void OffscreenSurfaceWgpu::setSwapInterval(const egl::ThreadSafeDisplay *display, EGLint interval)
{}

gl::Extents OffscreenSurfaceWgpu::getSize() const
{
    return gl::Extents(mWidth, mHeight, 1);
}


EGLint OffscreenSurfaceWgpu::getSwapBehavior() const
{
    return EGL_BUFFER_DESTROYED;
}

angle::Result OffscreenSurfaceWgpu::initializeContents(const gl::Context *context,
                                                       GLenum binding,
                                                       const gl::ImageIndex &imageIndex)
{
    // The clear of robust resource initialization is staged when the image is created, or its
    // contents are destroyed, or it is invalidated (FramebufferWgpu::invalidate()).
    return angle::Result::Continue;
}

angle::Result OffscreenSurfaceWgpu::getAttachmentRenderTarget(
    const gl::Context *context,
    GLenum binding,
    const gl::ImageIndex &imageIndex,
    GLsizei samples,
    FramebufferAttachmentRenderTarget **rtOut)
{
    if (binding == GL_BACK)
    {
        *rtOut = getSampleCount() > 1 ? &mMultisampledColorAttachment.renderTarget
                                      : &mColorAttachment.renderTarget;
    }
    else
    {
        ASSERT(binding == GL_DEPTH || binding == GL_STENCIL || binding == GL_DEPTH_STENCIL);
        *rtOut = &mDepthStencilAttachment.renderTarget;
    }

    return angle::Result::Continue;
}

angle::Result OffscreenSurfaceWgpu::initializeImpl(const egl::Display *display)
{
    DisplayWgpu *displayWgpu = webgpu::GetImpl(display);
    const DawnProcTable *wgpu   = displayWgpu->getProcs();
    webgpu::DeviceHandle device = displayWgpu->getDevice();

    if (mClientBufferType == EGL_WEBGPU_TEXTURE_ANGLE)
    {
        webgpu::TextureHandle externalTexture =
            webgpu::TextureHandle::Acquire(wgpu, reinterpret_cast<WGPUTexture>(mClientBuffer));
        ASSERT(externalTexture != nullptr);

        // Explicitly add-ref to hold on to the external reference
        wgpu->textureAddRef(externalTexture.get());

        const webgpu::Format *webgpuFormat = displayWgpu->getFormatForImportedTexture(
            mState.attributes, wgpu->textureGetFormat(externalTexture.get()));
        ASSERT(webgpuFormat);
        ANGLE_TRY(mColorAttachment.texture.initExternal(wgpu, webgpuFormat->getIntendedFormatID(),
                                                        webgpuFormat->getActualImageFormatID(),
                                                        externalTexture));

        webgpu::TextureViewHandle view;
        ANGLE_TRY(mColorAttachment.texture.createTextureViewSingleLevel(
            gl::LevelIndex(0), 0, view, WGPUTextureAspect_All, WGPUTextureFormat_Undefined));

        mColorAttachment.renderTarget.set(&mColorAttachment.texture, view, webgpu::LevelIndex(0), 0,
                                          mColorAttachment.texture.toWgpuTextureFormat());

        mWidth  = mColorAttachment.texture.getSize().width;
        mHeight = mColorAttachment.texture.getSize().height;

        if (getSampleCount() > 1)
        {
            ANGLE_TRY(createMultisampledColorAttachment(
                display, static_cast<uint32_t>(mWidth), static_cast<uint32_t>(mHeight),
                *webgpuFormat, &mColorAttachment, &mMultisampledColorAttachment));
        }
    }
    else
    {
        const egl::Config *config = mState.config;

        if (config->renderTargetFormat != GL_NONE)
        {
            const webgpu::Format &webgpuFormat = displayWgpu->getFormat(config->renderTargetFormat);
            WGPUTextureDescriptor desc         = mColorAttachment.texture.createTextureDescriptor(
                kSurfaceTextureUsage, WGPUTextureDimension_2D,
                {static_cast<uint32_t>(mWidth), static_cast<uint32_t>(mHeight), 1},
                webgpuFormat.getActualWgpuTextureFormat(), 1, 1);

            constexpr uint32_t level = 0;
            constexpr uint32_t layer = 0;

            ANGLE_TRY(mColorAttachment.texture.initImage(wgpu, webgpuFormat.getIntendedFormatID(),
                                                         webgpuFormat.getActualImageFormatID(),
                                                         device, gl::LevelIndex(level), desc));

            webgpu::TextureViewHandle view;
            ANGLE_TRY(mColorAttachment.texture.createTextureViewSingleLevel(
                gl::LevelIndex(level), layer, view, WGPUTextureAspect_All,
                WGPUTextureFormat_Undefined));
            mColorAttachment.renderTarget.set(&mColorAttachment.texture, view,
                                              webgpu::LevelIndex(level), layer,
                                              mColorAttachment.texture.toWgpuTextureFormat());
            if (getSampleCount() > 1)
            {
                // The single-sampled color buffer is written only by the resolves, which overwrite
                // all of it.
                ANGLE_TRY(createMultisampledColorAttachment(
                    display, static_cast<uint32_t>(mWidth), static_cast<uint32_t>(mHeight),
                    webgpuFormat, &mColorAttachment, &mMultisampledColorAttachment));
            }
            else
            {
                StageAttachmentInitialization(&mColorAttachment, webgpu::ImageHelper::Storage::New);
            }
        }

        if (config->depthStencilFormat != GL_NONE)
        {
            const webgpu::Format &webgpuFormat = displayWgpu->getFormat(config->depthStencilFormat);
            ANGLE_TRY(createDepthStencilAttachment(
                display, static_cast<uint32_t>(mWidth), static_cast<uint32_t>(mHeight),
                webgpuFormat, getSampleCount(), device, &mDepthStencilAttachment));
            StageAttachmentInitialization(&mDepthStencilAttachment,
                                          webgpu::ImageHelper::Storage::New);
        }
    }

    return angle::Result::Continue;
}

WindowSurfaceWgpu::WindowSurfaceWgpu(const egl::SurfaceState &surfaceState,
                                     EGLNativeWindowType window)
    : SurfaceWgpu(surfaceState), mNativeWindow(window)
{
    // The framebuffers of the surface draw into the multisampled color buffer if there is one.
    observeAttachmentImages(
        getSampleCount() > 1 ? &mMultisampledColorAttachment : &mColorAttachment,
        &mDepthStencilAttachment);
}

WindowSurfaceWgpu::~WindowSurfaceWgpu() {}

egl::Error WindowSurfaceWgpu::initialize(const egl::ThreadSafeDisplay *display)
{
    return angle::ResultToEGL(initializeImpl(static_cast<const egl::Display *>(display)));
}

void WindowSurfaceWgpu::destroy(const egl::ThreadSafeDisplay *display)
{
    mSurface   = nullptr;
    mColorAttachment.renderTarget.reset();
    mColorAttachment.texture.resetImage();
    mMultisampledColorAttachment.renderTarget.reset();
    mMultisampledColorAttachment.texture.resetImage();
    mDepthStencilAttachment.renderTarget.reset();
    mDepthStencilAttachment.texture.resetImage();
}

egl::Error WindowSurfaceWgpu::swap(const gl::Context *context, SurfaceSwapFeedback *feedback)
{
    return angle::ResultToEGL(swapImpl(context));
}

egl::Error WindowSurfaceWgpu::bindTexImage(const gl::Context *context,
                                           gl::Texture *texture,
                                           EGLint buffer)
{
    UNIMPLEMENTED();
    return egl::NoError();
}

egl::Error WindowSurfaceWgpu::releaseTexImage(const gl::Context *context, EGLint buffer)
{
    UNIMPLEMENTED();
    return egl::NoError();
}

void WindowSurfaceWgpu::setSwapInterval(const egl::ThreadSafeDisplay *display, EGLint interval)
{
    UNIMPLEMENTED();
}

gl::Extents WindowSurfaceWgpu::getSize() const
{
    return mCurrentSurfaceSize;
}

EGLint WindowSurfaceWgpu::getSwapBehavior() const
{
    UNIMPLEMENTED();
    return 0;
}

angle::Result WindowSurfaceWgpu::initializeContents(const gl::Context *context,
                                                    GLenum binding,
                                                    const gl::ImageIndex &imageIndex)
{
    // The clear of robust resource initialization is staged when the image is created, or its
    // contents are destroyed, or it is invalidated (FramebufferWgpu::invalidate()).
    return angle::Result::Continue;
}

void WindowSurfaceWgpu::attachToFramebuffer(const gl::Context *context,
                                            gl::Framebuffer *framebuffer)
{
    FramebufferWgpu *framebufferWgpu = GetImplAs<FramebufferWgpu>(framebuffer);
    framebufferWgpu->setBackbufferFlipY(true);
}

void WindowSurfaceWgpu::detachFromFramebuffer(gl::Framebuffer *framebuffer)
{
    FramebufferWgpu *framebufferWgpu = GetImplAs<FramebufferWgpu>(framebuffer);
    framebufferWgpu->setBackbufferFlipY(false);
}

angle::Result WindowSurfaceWgpu::getAttachmentRenderTarget(
    const gl::Context *context,
    GLenum binding,
    const gl::ImageIndex &imageIndex,
    GLsizei samples,
    FramebufferAttachmentRenderTarget **rtOut)
{
    if (binding == GL_BACK)
    {
        *rtOut = getSampleCount() > 1 ? &mMultisampledColorAttachment.renderTarget
                                      : &mColorAttachment.renderTarget;
    }
    else
    {
        ASSERT(binding == GL_DEPTH || binding == GL_STENCIL || binding == GL_DEPTH_STENCIL);
        *rtOut = &mDepthStencilAttachment.renderTarget;
    }

    return angle::Result::Continue;
}

angle::Result WindowSurfaceWgpu::initializeImpl(const egl::Display *display)
{
    DisplayWgpu *displayWgpu = webgpu::GetImpl(display);
    const DawnProcTable *wgpu     = displayWgpu->getProcs();
    webgpu::AdapterHandle adapter = displayWgpu->getAdapter();

    ANGLE_TRY(createWgpuSurface(display, &mSurface));

    gl::Extents size;
    ANGLE_TRY(getCurrentWindowSize(display, &size));

    WGPUSurfaceCapabilities surfaceCapabilities = WGPU_SURFACE_CAPABILITIES_INIT;
    WGPUStatus getCapabilitiesStatus =
        wgpu->surfaceGetCapabilities(mSurface.get(), adapter.get(), &surfaceCapabilities);
    if (getCapabilitiesStatus != WGPUStatus_Success)
    {
        ERR() << "wgpuSurfaceGetCapabilities failed: "
              << gl::FmtHex(static_cast<uint32_t>(getCapabilitiesStatus));
        return angle::Result::Stop;
    }

    const egl::Config *config = mState.config;
    ASSERT(config->renderTargetFormat != GL_NONE);
    mSurfaceTextureFormat = &displayWgpu->getFormat(config->renderTargetFormat);
    ANGLE_UNSAFE_TODO(
        ASSERT(std::find(surfaceCapabilities.formats,
                         surfaceCapabilities.formats + surfaceCapabilities.formatCount,
                         mSurfaceTextureFormat->getActualWgpuTextureFormat()) !=
               (surfaceCapabilities.formats + surfaceCapabilities.formatCount)));

    mSurfaceTextureUsage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc |
                           WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding;
    ASSERT((surfaceCapabilities.usages & mSurfaceTextureUsage) == mSurfaceTextureUsage);

    // Default to the always supported Fifo present mode. Use Mailbox if it's available.
    mPresentMode = WGPUPresentMode_Fifo;
    for (size_t i = 0; i < surfaceCapabilities.presentModeCount; i++)
    {
        if (ANGLE_UNSAFE_TODO(surfaceCapabilities.presentModes[i]) == WGPUPresentMode_Mailbox)
        {
            mPresentMode = WGPUPresentMode_Mailbox;
        }
    }

    if (config->depthStencilFormat != GL_NONE)
    {
        mDepthStencilFormat = &displayWgpu->getFormat(config->depthStencilFormat);
    }
    else
    {
        mDepthStencilFormat = nullptr;
    }

    ANGLE_TRY(configureSurface(display, size));
    ANGLE_TRY(updateCurrentTexture(display));

    return angle::Result::Continue;
}

angle::Result WindowSurfaceWgpu::swapImpl(const gl::Context *context)
{
    const egl::Display *display = context->getDisplay();
    ContextWgpu *contextWgpu    = webgpu::GetImpl(context);
    const DawnProcTable *wgpu   = webgpu::GetProcs(contextWgpu);

    if (getSampleCount() > 1)
    {
        // The samples of the multisampled color buffer are combined into the color buffer, which
        // is presented (OpenGL ES 3.0 specification, section 4.1.3).
        ANGLE_TRY(mMultisampledColorAttachment.renderTarget.resolve(contextWgpu));
    }
    else
    {
        // Record the updates staged for the presented image, such as its robust resource
        // initialization if nothing has drawn into it.
        ANGLE_TRY(mColorAttachment.texture.flushStagedUpdates(contextWgpu));
    }
    ANGLE_TRY(contextWgpu->flush(webgpu::RenderPassClosureReason::EGLSwapBuffers));

    wgpu->surfacePresent(mSurface.get());

    gl::Extents size;
    ANGLE_TRY(getCurrentWindowSize(display, &size));
    const bool resized = size != mCurrentSurfaceSize;
    if (resized)
    {
        ANGLE_TRY(configureSurface(display, size));
    }

    ANGLE_TRY(updateCurrentTexture(display));

    // eglSwapBuffers leaves the contents of the depth and stencil buffers, and of the multisampled
    // color buffer, undefined, and the color image is a different texture. Their robust resource
    // initialization is staged again.
    if (!resized && mDepthStencilFormat)
    {
        StageAttachmentInitialization(&mDepthStencilAttachment,
                                      webgpu::ImageHelper::Storage::Reused);
    }
    if (!resized && getSampleCount() > 1)
    {
        StageAttachmentInitialization(&mMultisampledColorAttachment,
                                      webgpu::ImageHelper::Storage::Reused);
    }

    return angle::Result::Continue;
}

angle::Result WindowSurfaceWgpu::configureSurface(const egl::Display *display,
                                                  const gl::Extents &size)
{
    DisplayWgpu *displayWgpu = webgpu::GetImpl(display);
    const DawnProcTable *wgpu   = displayWgpu->getProcs();
    webgpu::DeviceHandle device = displayWgpu->getDevice();

    ASSERT(mSurfaceTextureFormat != nullptr);

    WGPUSurfaceConfiguration surfaceConfig   = WGPU_SURFACE_CONFIGURATION_INIT;
    surfaceConfig.device                     = device.get();
    surfaceConfig.format                     = mSurfaceTextureFormat->getActualWgpuTextureFormat();
    surfaceConfig.usage                      = mSurfaceTextureUsage;
    surfaceConfig.width                      = size.width;
    surfaceConfig.height                     = size.height;
    surfaceConfig.presentMode                = mPresentMode;

    wgpu->surfaceConfigure(mSurface.get(), &surfaceConfig);

    if (getSampleCount() > 1)
    {
        ANGLE_TRY(createMultisampledColorAttachment(
            display, static_cast<uint32_t>(size.width), static_cast<uint32_t>(size.height),
            *mSurfaceTextureFormat, &mColorAttachment, &mMultisampledColorAttachment));
    }

    if (mDepthStencilFormat)
    {
        ANGLE_TRY(createDepthStencilAttachment(
            display, static_cast<uint32_t>(size.width), static_cast<uint32_t>(size.height),
            *mDepthStencilFormat, getSampleCount(), device, &mDepthStencilAttachment));
        StageAttachmentInitialization(&mDepthStencilAttachment, webgpu::ImageHelper::Storage::New);
    }

    mCurrentSurfaceSize = size;
    return angle::Result::Continue;
}

angle::Result WindowSurfaceWgpu::updateCurrentTexture(const egl::Display *display)
{
    DisplayWgpu *displayWgpu  = webgpu::GetImpl(display);
    const DawnProcTable *wgpu = displayWgpu->getProcs();

    WGPUSurfaceTexture surfaceTexture = WGPU_SURFACE_TEXTURE_INIT;
    wgpu->surfaceGetCurrentTexture(mSurface.get(), &surfaceTexture);
    webgpu::TextureHandle texture = webgpu::TextureHandle::Acquire(wgpu, surfaceTexture.texture);
    if (surfaceTexture.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
        surfaceTexture.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal)
    {
        ERR() << "wgpuSurfaceGetCurrentTexture failed: "
              << gl::FmtHex(static_cast<uint32_t>(surfaceTexture.status));
        return angle::Result::Stop;
    }

    WGPUTextureFormat wgpuFormat   = wgpu->textureGetFormat(texture.get());
    angle::FormatID angleFormat    = webgpu::GetFormatIDFromWgpuTextureFormat(wgpuFormat);

    ANGLE_TRY(mColorAttachment.texture.initExternal(wgpu, angleFormat, angleFormat, texture));

    webgpu::TextureViewHandle view;
    ANGLE_TRY(mColorAttachment.texture.createTextureViewSingleLevel(
        gl::LevelIndex(0), 0, view, WGPUTextureAspect_All, WGPUTextureFormat_Undefined));

    mColorAttachment.renderTarget.set(&mColorAttachment.texture, view, webgpu::LevelIndex(0), 0,
                                      wgpuFormat);
    // The swap chain reuses its textures. When the config is multisampled, the texture is written
    // only by the resolves, which overwrite all of it.
    if (getSampleCount() == 1)
    {
        StageAttachmentInitialization(&mColorAttachment, webgpu::ImageHelper::Storage::Reused);
    }

    return angle::Result::Continue;
}

}  // namespace rx
