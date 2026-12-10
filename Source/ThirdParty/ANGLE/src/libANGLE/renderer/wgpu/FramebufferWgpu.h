//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// FramebufferWgpu.h:
//    Defines the class interface for FramebufferWgpu, implementing FramebufferImpl.
//

#ifndef LIBANGLE_RENDERER_WGPU_FRAMEBUFFERWGPU_H_
#define LIBANGLE_RENDERER_WGPU_FRAMEBUFFERWGPU_H_

#include "libANGLE/renderer/FramebufferImpl.h"
#include "libANGLE/renderer/RenderTargetCache.h"
#include "libANGLE/renderer/wgpu/RenderTargetWgpu.h"
#include "libANGLE/renderer/wgpu/UtilsWgpu.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"

namespace rx
{

class FramebufferWgpu : public FramebufferImpl
{
  public:
    FramebufferWgpu(const gl::FramebufferState &state);
    ~FramebufferWgpu() override;

    angle::Result discard(const gl::Context *context,
                          size_t count,
                          const GLenum *attachments) override;
    angle::Result invalidate(const gl::Context *context,
                             size_t count,
                             const GLenum *attachments) override;
    angle::Result invalidateSub(const gl::Context *context,
                                size_t count,
                                const GLenum *attachments,
                                const gl::Rectangle &area) override;

    angle::Result clear(const gl::Context *context, GLbitfield mask) override;
    angle::Result clearBufferfv(const gl::Context *context,
                                GLenum buffer,
                                GLint drawbuffer,
                                const GLfloat *values) override;
    angle::Result clearBufferuiv(const gl::Context *context,
                                 GLenum buffer,
                                 GLint drawbuffer,
                                 const GLuint *values) override;
    angle::Result clearBufferiv(const gl::Context *context,
                                GLenum buffer,
                                GLint drawbuffer,
                                const GLint *values) override;
    angle::Result clearBufferfi(const gl::Context *context,
                                GLenum buffer,
                                GLint drawbuffer,
                                GLfloat depth,
                                GLint stencil) override;

    angle::Result readPixels(const gl::Context *context,
                             const gl::Rectangle &area,
                             GLenum format,
                             GLenum type,
                             const gl::PixelPackState &pack,
                             gl::Buffer *packBuffer,
                             void *pixels) override;

    angle::Result blit(const gl::Context *context,
                       const gl::Rectangle &sourceArea,
                       const gl::Rectangle &destArea,
                       GLbitfield mask,
                       GLenum filter) override;
    angle::Result blitRanges(const gl::Context *context, const gl::BlitRanges &ranges) override;

    gl::FramebufferStatus checkStatus(const gl::Context *context) const override;

    angle::Result syncState(const gl::Context *context,
                            GLenum binding,
                            const gl::Framebuffer::DirtyBits &dirtyBits,
                            gl::Command command) override;

    angle::Result getSamplePosition(const gl::Context *context,
                                    size_t index,
                                    GLfloat *xy) const override;

    RenderTargetWgpu *getReadPixelsRenderTarget() const;
    // Replaces the read render target `renderTarget`, whose staged updates are recorded, with the
    // render target that a read reads: the color buffer that the multisampled color buffer of a
    // default framebuffer is resolved into, after the resolve, else `renderTarget` itself.
    angle::Result getResolvedReadRenderTarget(ContextWgpu *contextWgpu,
                                              RenderTargetWgpu **renderTarget);

    angle::Result flushOneColorAttachmentUpdate(const gl::Context *context, uint32_t colorIndexGL);

    angle::Result flushAttachmentUpdates(const gl::Context *context,
                                         gl::DrawBufferMask dirtyColorAttachments,
                                         bool dirtyDepthStencilAttachment);

    // Starts a render pass of the framebuffer with all its attachments, after the updates staged
    // for them. It does the staged clears that it can with its load operations
    // (flushAttachmentUpdatesForRenderPass()), and loads the attachments otherwise.
    angle::Result startNewRenderPass(ContextWgpu *contextWgpu);

    // WGPU's Framebuffer coordinates are Y down. OpenGL's are Y up. This corrects the coordinates
    // of the read area based on the currently active RenderTarget.
    gl::Rectangle getReadArea(const gl::Context *context, const gl::Rectangle &glArea) const;

    const gl::DrawBuffersArray<WGPUTextureFormat> &getCurrentColorAttachmentFormats() const
    {
        return mCurrentColorAttachmentFormats;
    }

    WGPUTextureFormat getCurrentDepthStencilAttachmentFormat() const
    {
        return mCurrentDepthStencilFormat;
    }

    // The color attachments whose format has no alpha, but which are stored in a format with alpha.
    // Their alpha is 1 (OpenGL ES 3.0 section 4.1), so draws must not write it.
    gl::DrawBufferMask getEmulatedAlphaAttachmentMask() const
    {
        return mEmulatedAlphaAttachmentMask;
    }

    // The WebGPU sample count of the attachments, which the render pipelines must have.
    uint32_t getCurrentSampleCount() const { return mCurrentSampleCount; }

    // Whether the framebuffer is rendered to with a negated y coordinate, so that the bottom row
    // in GL window coordinates is the last row of its images in the y-down WebGPU coordinates. A
    // window surface is flipped, and GL_FRAMEBUFFER_FLIP_Y_MESA (GL_MESA_framebuffer_flip_y)
    // inverts the flip of a framebuffer, as in FramebufferMtl::getFlipY().
    void setBackbufferFlipY(bool flipY) { mBackbufferFlipY = flipY; }
    bool getFlipY() const override { return mBackbufferFlipY != mState.getFlipY(); }

  private:
    // The descriptor of a render pass of the framebuffer with all its attachments, which loads and
    // stores them.
    webgpu::PackedRenderPassDescriptor createRenderPassDesc() const;
    // Records the updates staged for the attachments before the render pass `renderPassDesc` of
    // the framebuffer, except the clears of an attachment that the render pass can do with its
    // load operations, which are set in `renderPassDesc` instead.
    angle::Result flushAttachmentUpdatesForRenderPass(
        ContextWgpu *contextWgpu,
        webgpu::PackedRenderPassDescriptor *renderPassDesc);
    // Whether updates are staged for the level of an attachment.
    bool hasAttachmentStagedUpdates() const;

    // With robust resource initialization, stages the clear of robust resource initialization on
    // the invalidated attachments. If `area` is given, only on those that it covers entirely.
    angle::Result invalidateImpl(const gl::Context *context,
                                 size_t count,
                                 const GLenum *attachments,
                                 const gl::Rectangle *area);

    gl::ColorF getClearColorWithCorrectAlpha(const gl::ColorF &clearValue, size_t drawBufferIndex);

    angle::Result clearImpl(const gl::Context *context,
                            gl::DrawBufferMask clearColorBuffers,
                            bool clearDepth,
                            bool clearStencil,
                            const gl::ColorF &clearColorValue,
                            float clearDepthValue,
                            uint32_t clearStencilValue);

    void updateCurrentSampleCount();

    angle::Result blitColorAttachment(const gl::Context *context,
                                      const BlitGeometry &geometry,
                                      RenderTargetWgpu *readRenderTarget,
                                      RenderTargetWgpu *drawRenderTarget,
                                      GLenum filter);

    angle::Result blitDepthStencilAttachment(const gl::Context *context,
                                             const BlitGeometry &geometry,
                                             RenderTargetWgpu *readRenderTarget,
                                             RenderTargetWgpu *drawRenderTarget,
                                             bool blitDepth,
                                             bool blitStencil);

    // Copies the destination texels that the blit writes from the source texels of the same size
    // at srcOrigin.
    angle::Result blitWithDirectCopy(ContextWgpu *contextWgpu,
                                     RenderTargetWgpu *readRenderTarget,
                                     RenderTargetWgpu *drawRenderTarget,
                                     const BlitGeometry &geometry,
                                     const gl::Offset &srcOrigin,
                                     WGPUTextureAspect aspect);

    angle::Result getBlitImageAndSize(ContextWgpu *contextWgpu,
                                      RenderTargetWgpu *renderTarget,
                                      webgpu::ImageHelper **imageOut,
                                      WGPUExtent3D *levelSizeOut);

    RenderTargetCache<RenderTargetWgpu> mRenderTargetCache;

    gl::DrawBuffersArray<WGPUTextureFormat> mCurrentColorAttachmentFormats;
    gl::DrawBufferMask mEmulatedAlphaAttachmentMask;
    WGPUTextureFormat mCurrentDepthStencilFormat = WGPUTextureFormat_Undefined;
    uint32_t mCurrentSampleCount                 = 1;

    // Whether this framebuffer is a window surface, which is rendered to with a negated y
    // coordinate.
    bool mBackbufferFlipY = false;
};

}  // namespace rx

#endif  // LIBANGLE_RENDERER_WGPU_FRAMEBUFFERWGPU_H_
