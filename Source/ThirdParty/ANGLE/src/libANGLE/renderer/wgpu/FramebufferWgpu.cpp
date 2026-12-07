//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// FramebufferWgpu.cpp:
//    Implements the class methods for FramebufferWgpu.
//

#include "libANGLE/renderer/wgpu/FramebufferWgpu.h"
#include "common/unsafe_buffers.h"

#include <__config>

#include "common/Color.h"
#include "common/debug.h"
#include "common/mathutil.h"
#include "libANGLE/Context.h"
#include "libANGLE/angletypes.h"
#include "libANGLE/formatutils.h"
#include "libANGLE/renderer/wgpu/BufferWgpu.h"
#include "libANGLE/renderer/wgpu/ContextWgpu.h"
#include "libANGLE/renderer/wgpu/RenderTargetWgpu.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"
#include "webgpu/webgpu.h"

namespace rx
{

FramebufferWgpu::FramebufferWgpu(const gl::FramebufferState &state) : FramebufferImpl(state)
{
    mCurrentColorAttachmentFormats.fill(WGPUTextureFormat_Undefined);
}

FramebufferWgpu::~FramebufferWgpu() {}

angle::Result FramebufferWgpu::discard(const gl::Context *context,
                                       size_t count,
                                       const GLenum *attachments)
{
    return invalidateImpl(context, count, attachments, nullptr);
}

angle::Result FramebufferWgpu::invalidate(const gl::Context *context,
                                          size_t count,
                                          const GLenum *attachments)
{
    return invalidateImpl(context, count, attachments, nullptr);
}

angle::Result FramebufferWgpu::invalidateSub(const gl::Context *context,
                                             size_t count,
                                             const GLenum *attachments,
                                             const gl::Rectangle &area)
{
    // The invalidated region of an attachment may keep its contents (OpenGL ES 3.0 section 4.5),
    // so a region that doesn't cover an attachment entirely leaves it as is.
    return invalidateImpl(context, count, attachments, &area);
}

angle::Result FramebufferWgpu::invalidateImpl(const gl::Context *context,
                                              size_t count,
                                              const GLenum *attachments,
                                              const gl::Rectangle *area)
{
    // The contents of the invalidated attachments become undefined (OpenGL ES 3.0 section 4.5).
    // With robust resource initialization they read the initialization values instead. The clear is
    // staged, so that the next render pass into the attachment can do it with its load operations,
    // and every other use of the image records it first. Staging the clear makes the framebuffers
    // that use the image record it at their next sync, which also ends the current render pass.
    if (!context->isRobustResourceInitEnabled())
    {
        return angle::Result::Continue;
    }

    gl::DrawBufferMask invalidateColor;
    bool invalidateDepth   = false;
    bool invalidateStencil = false;
    for (size_t i = 0; i < count; ++i)
    {
        const GLenum attachment = ANGLE_UNSAFE_TODO(attachments[i]);
        switch (attachment)
        {
            case GL_COLOR:
                invalidateColor.set(0);
                break;
            case GL_DEPTH:
            case GL_DEPTH_ATTACHMENT:
                invalidateDepth = true;
                break;
            case GL_STENCIL:
            case GL_STENCIL_ATTACHMENT:
                invalidateStencil = true;
                break;
            case GL_DEPTH_STENCIL_ATTACHMENT:
                invalidateDepth   = true;
                invalidateStencil = true;
                break;
            default:
                ASSERT(attachment >= GL_COLOR_ATTACHMENT0 &&
                       attachment < GL_COLOR_ATTACHMENT0 + gl::IMPLEMENTATION_MAX_DRAW_BUFFERS);
                invalidateColor.set(attachment - GL_COLOR_ATTACHMENT0);
                break;
        }
    }

    auto stageClear = [area](RenderTargetWgpu *renderTarget, bool clearDepth, bool clearStencil) {
        webgpu::ImageHelper *image = renderTarget ? renderTarget->getImage() : nullptr;
        if (image == nullptr || !image->isInitialized())
        {
            return;
        }
        if (area != nullptr)
        {
            const WGPUExtent3D size = image->getLevelSize(renderTarget->getLevelIndex());
            const bool coversAttachment =
                area->x <= 0 && area->y <= 0 &&
                static_cast<int64_t>(area->x) + area->width >= static_cast<int64_t>(size.width) &&
                static_cast<int64_t>(area->y) + area->height >= static_cast<int64_t>(size.height);
            if (!coversAttachment)
            {
                return;
            }
        }
        image->stageRobustResourceClearOfLayer(renderTarget->getGlLevel(), renderTarget->getLayer(),
                                               clearDepth, clearStencil);
    };

    for (size_t colorIndexGL : invalidateColor)
    {
        stageClear(mRenderTargetCache.getColors()[colorIndexGL], false, false);
    }

    // Only the invalidated aspects of a packed depth/stencil image are cleared, and only those
    // that are attached.
    invalidateDepth   = invalidateDepth && mState.hasDepth();
    invalidateStencil = invalidateStencil && mState.hasStencil();
    if (invalidateDepth || invalidateStencil)
    {
        stageClear(mRenderTargetCache.getDepthStencil(), invalidateDepth, invalidateStencil);
    }

    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::clear(const gl::Context *context, GLbitfield mask)
{
    const bool clearColor   = IsMaskFlagSet(mask, static_cast<GLbitfield>(GL_COLOR_BUFFER_BIT));
    const bool clearDepth   = IsMaskFlagSet(mask, static_cast<GLbitfield>(GL_DEPTH_BUFFER_BIT));
    const bool clearStencil = IsMaskFlagSet(mask, static_cast<GLbitfield>(GL_STENCIL_BUFFER_BIT));

    gl::ColorF clearColorValue = context->getState().getColorClearValue();
    gl::DrawBufferMask clearColorBuffers =
        clearColor ? mState.getEnabledDrawBuffers() : gl::DrawBufferMask();

    uint32_t clearStencilValue = static_cast<uint32_t>(context->getState().getStencilClearValue());

    float clearDepthValue = context->getState().getDepthClearValue();

    return clearImpl(context, clearColorBuffers, clearDepth, clearStencil, clearColorValue,
                     clearDepthValue, clearStencilValue);
}

gl::ColorF FramebufferWgpu::getClearColorWithCorrectAlpha(const gl::ColorF &clearValue,
                                                          size_t drawBufferIndex)
{
    webgpu::ImageHelper *colorImage = mRenderTargetCache.getColors()[drawBufferIndex]->getImage();
    const angle::Format &dstIntendedFormat = angle::Format::Get(colorImage->getIntendedFormatID());
    const angle::Format &dstActualFormat   = angle::Format::Get(colorImage->getActualFormatID());
    // If the intended format does not have alpha bits, but the texture is backed by an actual
    // format with alpha bits, ensure the alpha bits are cleared to 1.0.
    if (dstIntendedFormat.alphaBits == 0 && dstActualFormat.alphaBits != 0)
    {
        return gl::ColorF(clearValue.red, clearValue.green, clearValue.blue, 1.0);
    }

    return clearValue;
}

angle::Result FramebufferWgpu::clearImpl(const gl::Context *context,
                                         gl::DrawBufferMask clearColorBuffers,
                                         bool clearDepth,
                                         bool clearStencil,
                                         const gl::ColorF &clearColorValue,
                                         float clearDepthValue,
                                         uint32_t clearStencilValue)
{
    const bool clearColor = clearColorBuffers.any();

    ASSERT(clearDepth || clearStencil || clearColor);

    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);

    // This function assumes that only enabled attachments are asked to be cleared.
    ASSERT((clearColorBuffers & mState.getEnabledDrawBuffers()) == clearColorBuffers);
    ASSERT(!clearDepth || mState.getDepthAttachment() != nullptr);
    ASSERT(!clearStencil || mState.getStencilAttachment() != nullptr);

    // The front-end should ensure we don't attempt to clear color if all channels are masked.
    ASSERT(!clearColor || context->getState().getBlendStateExt().getColorMaskBits() != 0);
    // The front-end should ensure we don't attempt to clear depth if depth write is disabled.
    ASSERT(!clearDepth || context->getState().getDepthStencilState().depthMask);
    // The front-end should ensure we don't attempt to clear stencil if all bits are masked.
    ASSERT(!clearStencil ||
           static_cast<uint8_t>(context->getState().getDepthStencilState().stencilWritemask) != 0);

    gl::Rectangle renderArea(0, 0, mState.getDimensions().width, mState.getDimensions().height);
    gl::Rectangle scissoredRenderArea = ClipRectToScissor(context->getState(), renderArea, false);
    if (scissoredRenderArea.empty())
    {
        return angle::Result::Continue;
    }
    const bool scissoredClear = scissoredRenderArea != renderArea;
    // TODO(anglebug.com/474131922): could avoid a clearWithDraw if a masked out channel is not
    // present in the `internalFormat` that's being cleared. Vulkan does this.
    const bool maskedClearColor =
        clearColor && (context->getState().getBlendStateExt().getColorMaskBits() !=
                       context->getState().getBlendStateExt().getAllColorMaskBits());
    GLuint allStencilBits =
        angle::BitMask<GLuint>(context->getState().getDrawFramebuffer()->getStencilBitCount());
    const bool maskedClearStencil =
        clearStencil && ((context->getState().getDepthStencilState().stencilWritemask &
                          allStencilBits) != allStencilBits);
    const bool clearWithDraw = scissoredClear || maskedClearColor || maskedClearStencil;

    if (clearWithDraw)
    {
        // The draw of the clear comes after the updates staged for the attachments, such as their
        // robust resource initialization. The sync of the clear doesn't record them.
        ANGLE_TRY(flushAttachmentUpdates(context, mState.getColorAttachmentsMask(), true));

        // If a scissor, need to flip the clearArea if this framebuffer is flipped.
        if (flipY())
        {
            scissoredRenderArea.y =
                mState.getDimensions().height - scissoredRenderArea.y - scissoredRenderArea.height;
        }

        webgpu::UtilsWgpu::ClearParams clearParams{
            .clearArea         = scissoredRenderArea,
            .colorMasks        = context->getState().getBlendStateExt().getColorMaskBits(),
            .clearColorBuffers = clearColor ? clearColorBuffers : gl::DrawBufferMask(),
            // RGB textures backed by the RGBA format will have their alpha cleared to 1.0 by the
            // draw.
            .clearColorValue =
                clearColor ? std::optional<gl::ColorF>(clearColorValue) : std::nullopt,
            .clearDepthValue = clearDepth ? std::optional<float>(clearDepthValue) : std::nullopt,
            .clearStencilValue =
                clearStencil ? std::optional<uint32_t>(clearStencilValue) : std::nullopt,
            .stencilWriteMask =
                clearStencil ? std::optional<uint32_t>(
                                   context->getState().getDepthStencilState().stencilWritemask)
                             : std::nullopt,
            .colorTargets = clearColor ? &mRenderTargetCache.getColors() : nullptr,
            .depthStencilTarget =
                clearDepth || clearStencil ? mRenderTargetCache.getDepthStencil() : nullptr,
        };

        return contextWgpu->getUtils()->clear(contextWgpu, std::move(clearParams));
    }

    // The clear overwrites the cleared aspects of the attachments entirely, so the updates staged
    // for them before it are dropped, as a staged update drops those that it overwrites
    // (ImageHelper::removeStagedUpdatesSupersededBy()).
    for (size_t colorIndexGL : clearColorBuffers)
    {
        mRenderTargetCache.getColorDraw(mState, colorIndexGL)
            ->removeImageStagedUpdatesSupersededByClear(false, false);
    }
    if (clearDepth || clearStencil)
    {
        mRenderTargetCache.getDepthStencil()->removeImageStagedUpdatesSupersededByClear(
            clearDepth, clearStencil);
    }

    // Clear with the load operations of the render pass of the framebuffer, with all its
    // attachments, as for a draw (startNewRenderPass()). The render pass loads the attachments that
    // are not cleared, or does the staged clears that it can do with its load operations, and
    // records the other updates staged for them before it. The next draw continues it instead of
    // starting another one. If a clear started the current render pass and it has no command yet,
    // its load operations are changed instead (as in
    // FramebufferMtl::clearWithLoadOpRenderPassStarted()), unless updates are staged for the
    // attachments, which come after that render pass.
    webgpu::PackedRenderPassDescriptor *renderPassDesc =
        contextWgpu->getRenderPassDescForLoadOpClear();
    if (renderPassDesc == nullptr ||
        !webgpu::HaveSameAttachments(*renderPassDesc, createRenderPassDesc()) ||
        hasAttachmentStagedUpdates())
    {
        ANGLE_TRY(startNewRenderPass(contextWgpu));
        contextWgpu->setDrawsContinueRenderPass();
        renderPassDesc = contextWgpu->getRenderPassDescForLoadOpClear();
        ASSERT(renderPassDesc != nullptr);
    }

    // Each clear sets the cleared buffers to the clear values (OpenGL ES 3.0 section 4.2.3), so the
    // cleared attachments get this clear's values. The other attachments keep their load
    // operations, which may be the clears of an earlier clear.
    ASSERT((clearColorBuffers & mState.getColorAttachmentsMask()) == clearColorBuffers);
    size_t colorAttachmentIndex = 0;
    for (size_t colorIndexGL : mState.getColorAttachmentsMask())
    {
        if (clearColorBuffers.test(colorIndexGL))
        {
            webgpu::PackedRenderPassColorAttachment &colorAttachment =
                renderPassDesc->colorAttachments[colorAttachmentIndex];
            colorAttachment.loadOp = WGPULoadOp_Clear;
            colorAttachment.clearValue =
                getClearColorWithCorrectAlpha(clearColorValue, colorIndexGL);
        }
        ++colorAttachmentIndex;
    }

    if (clearDepth || clearStencil)
    {
        ASSERT(renderPassDesc->depthStencilAttachment.has_value());
        webgpu::PackedRenderPassDepthStencilAttachment &dsAttachment =
            renderPassDesc->depthStencilAttachment.value();
        if (clearDepth)
        {
            ASSERT(!dsAttachment.depthReadOnly);
            dsAttachment.depthLoadOp     = WGPULoadOp_Clear;
            dsAttachment.depthClearValue = clearDepthValue;
        }
        if (clearStencil)
        {
            ASSERT(!dsAttachment.stencilReadOnly);
            dsAttachment.stencilLoadOp     = WGPULoadOp_Clear;
            dsAttachment.stencilClearValue = clearStencilValue;
        }
    }
    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::clearBufferfv(const gl::Context *context,
                                             GLenum buffer,
                                             GLint drawbuffer,
                                             const GLfloat *values)
{
    bool clearDepth       = false;
    float clearDepthValue = 0.0;

    gl::DrawBufferMask clearColorBuffers;
    gl::ColorF clearColorValue;

    if (buffer == GL_DEPTH)
    {
        clearDepth      = true;
        clearDepthValue = values[0];
    }
    else
    {
        clearColorBuffers.set(drawbuffer);
        clearColorValue = ANGLE_UNSAFE_TODO(gl::ColorF(values[0], values[1], values[2], values[3]));
    }

    return clearImpl(context, clearColorBuffers, clearDepth, /*clearStencil=*/false,
                     clearColorValue, clearDepthValue, /*clearStencilValue=*/0);
}

angle::Result FramebufferWgpu::clearBufferuiv(const gl::Context *context,
                                              GLenum buffer,
                                              GLint drawbuffer,
                                              const GLuint *values)
{
    gl::DrawBufferMask clearColorBuffers;
    gl::ColorF clearColorValue;

    clearColorBuffers.set(drawbuffer);
    clearColorValue =
        gl::ColorF(gl::bitCast<float>(values[0]), gl::bitCast<float>(ANGLE_UNSAFE_TODO(values[1])),
                   gl::bitCast<float>(ANGLE_UNSAFE_TODO(values[2])),
                   gl::bitCast<float>(ANGLE_UNSAFE_TODO(values[3])));

    return clearImpl(context, clearColorBuffers, /*clearDepth=*/false, /*clearStencil=*/false,
                     clearColorValue, /*clearDepthValue=*/0.0, /*clearStencilValue=*/0);
}

angle::Result FramebufferWgpu::clearBufferiv(const gl::Context *context,
                                             GLenum buffer,
                                             GLint drawbuffer,
                                             const GLint *values)
{
    bool clearStencil          = false;
    uint32_t clearStencilValue = 0;

    gl::DrawBufferMask clearColorBuffers;
    gl::ColorF clearColorValue;

    if (buffer == GL_STENCIL)
    {
        clearStencil      = true;
        clearStencilValue = static_cast<uint32_t>(values[0]);
    }
    else
    {
        clearColorBuffers.set(drawbuffer);
        clearColorValue = gl::ColorF(gl::bitCast<float>(values[0]),
                                     gl::bitCast<float>(ANGLE_UNSAFE_TODO(values[1])),
                                     gl::bitCast<float>(ANGLE_UNSAFE_TODO(values[2])),
                                     gl::bitCast<float>(ANGLE_UNSAFE_TODO(values[3])));
    }

    return clearImpl(context, clearColorBuffers, /*clearDepth=*/false, clearStencil,
                     clearColorValue, /*clearDepthValue=*/0.0, clearStencilValue);
}

angle::Result FramebufferWgpu::clearBufferfi(const gl::Context *context,
                                             GLenum buffer,
                                             GLint drawbuffer,
                                             GLfloat depth,
                                             GLint stencil)
{
    return clearImpl(context, gl::DrawBufferMask(), /*clearDepth=*/true, /*clearStencil=*/true,
                     gl::ColorF(), depth, static_cast<uint32_t>(stencil));
}

angle::Result FramebufferWgpu::readPixels(const gl::Context *context,
                                          const gl::Rectangle &origArea,
                                          GLenum format,
                                          GLenum type,
                                          const gl::PixelPackState &pack,
                                          gl::Buffer *packBuffer,
                                          void *ptrOrOffset)
{
    // Get the pointer to write to from the argument or the pack buffer
    GLubyte *pixels = nullptr;
    if (packBuffer != nullptr)
    {
        UNREACHABLE();
    }
    else
    {
        pixels = reinterpret_cast<GLubyte *>(ptrOrOffset);
    }

    // Clip read area to framebuffer.
    const gl::Extents fbSize = getState().getReadPixelsAttachment(format)->getSize();
    const gl::Rectangle fbRect(0, 0, fbSize.width, fbSize.height);
    gl::Rectangle clippedArea;
    if (!ClipRectangle(origArea, fbRect, &clippedArea))
    {
        // nothing to read
        return angle::Result::Continue;
    }
    gl::Rectangle flippedArea = getReadArea(context, clippedArea);

    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);

    GLuint outputSkipBytes = 0;
    PackPixelsParams params;
    ANGLE_TRY(webgpu::ImageHelper::getReadPixelsParams(contextWgpu, pack, packBuffer, format, type,
                                                       origArea, clippedArea, &params,
                                                       &outputSkipBytes));

    if (flipY())
    {
        params.reverseRowOrder = !params.reverseRowOrder;
    }

    // Does not handle reading from depth/stencil buffer(s).
    ASSERT(format != GL_DEPTH_COMPONENT && format != GL_STENCIL_INDEX);

    RenderTargetWgpu *readRT = getReadPixelsRenderTarget();
    uint32_t layer           = readRT->getLayer();

    // The read comes after the updates staged for the attachment. The sync of the framebuffer may
    // have left them staged, as for a draw or a clear that records nothing.
    ANGLE_TRY(readRT->flushImageStagedUpdates(contextWgpu));

    webgpu::ImageHelper *sourceImageHelper = readRT->getImage();
    ANGLE_UNSAFE_TODO(ANGLE_TRY(
        sourceImageHelper->readPixels(contextWgpu, flippedArea, params, readRT->getLevelIndex(),
                                      layer, static_cast<uint8_t *>(pixels) + outputSkipBytes)));

    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::blit(const gl::Context *context,
                                    const gl::Rectangle &sourceArea,
                                    const gl::Rectangle &destArea,
                                    GLbitfield mask,
                                    GLenum filter)
{
    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);
    bool blitColor           = IsMaskFlagSet(mask, static_cast<GLbitfield>(GL_COLOR_BUFFER_BIT));
    bool blitDepth           = IsMaskFlagSet(mask, static_cast<GLbitfield>(GL_DEPTH_BUFFER_BIT));
    bool blitStencil         = IsMaskFlagSet(mask, static_cast<GLbitfield>(GL_STENCIL_BUFFER_BIT));

    const gl::Framebuffer *readFBO = context->getState().getReadFramebuffer();
    FramebufferWgpu *readFBOWgpu   = GetImplAs<FramebufferWgpu>(readFBO);
    bool srcFlipY                  = readFBOWgpu->flipY();
    bool dstFlipY                  = flipY();

    const gl::Rectangle *scissor = nullptr;
    if (context->getState().isScissorTestEnabled())
    {
        scissor = &context->getState().getScissor();
    }

    if (blitColor)
    {
        RenderTargetWgpu *readRenderTarget = readFBOWgpu->getReadPixelsRenderTarget();
        ASSERT(readRenderTarget);

        const gl::DrawBufferMask &drawBufferMask = mState.getEnabledDrawBuffers();
        for (size_t drawBufferIdx : drawBufferMask)
        {
            RenderTargetWgpu *drawRenderTarget =
                mRenderTargetCache.getColorDraw(mState, drawBufferIdx);
            ASSERT(drawRenderTarget);

            if (formatsAndSizesMatchForDirectCopy(context, readFBOWgpu, readRenderTarget,
                                                  drawRenderTarget, sourceArea, destArea))
            {
                ANGLE_TRY(blitWithDirectCopy(contextWgpu, readRenderTarget, drawRenderTarget,
                                             sourceArea, destArea, srcFlipY, dstFlipY,
                                             WGPUTextureAspect_All));
            }
            else
            {
                ANGLE_TRY(blitWithShader(context, readRenderTarget, drawRenderTarget, sourceArea,
                                         destArea, filter, srcFlipY, dstFlipY,
                                         WGPUTextureAspect_All, scissor));
            }
        }
    }

    if (blitDepth || blitStencil)
    {
        RenderTargetWgpu *readRT = readFBOWgpu->mRenderTargetCache.getDepthStencil();
        RenderTargetWgpu *drawRT = mRenderTargetCache.getDepthStencil();

        if (readRT && drawRT)
        {
            WGPUTextureAspect aspect = WGPUTextureAspect_All;
            if (blitDepth && blitStencil)
            {
                aspect = WGPUTextureAspect_All;
            }
            else if (blitDepth)
            {
                aspect = WGPUTextureAspect_DepthOnly;
            }
            else if (blitStencil)
            {
                aspect = WGPUTextureAspect_StencilOnly;
            }

            if (formatsAndSizesMatchForDirectCopy(context, readFBOWgpu, readRT, drawRT, sourceArea,
                                                  destArea))
            {
                ANGLE_TRY(blitWithDirectCopy(contextWgpu, readRT, drawRT, sourceArea, destArea,
                                             srcFlipY, dstFlipY, aspect));
            }
            else
            {
                // The other blits record the updates staged for both images first
                // (getBlitImageAndSize()).
                ANGLE_TRY(readRT->getImage()->flushStagedUpdates(contextWgpu));
                ANGLE_TRY(drawRT->getImage()->flushStagedUpdates(contextWgpu));
                UNIMPLEMENTED();
            }
        }
    }

    return angle::Result::Continue;
}

gl::FramebufferStatus FramebufferWgpu::checkStatus(const gl::Context *context) const
{
    return gl::FramebufferStatus::Complete();
}

angle::Result FramebufferWgpu::syncState(const gl::Context *context,
                                         GLenum binding,
                                         const gl::Framebuffer::DirtyBits &dirtyBits,
                                         gl::Command command)
{
    ContextWgpu *contextWgpu         = webgpu::GetImpl(context);
    bool dirtyDepthStencilAttachment = false;
    ASSERT(dirtyBits.any());

    gl::DrawBufferMask dirtyColorAttachments;
    for (size_t dirtyBit : dirtyBits)
    {
        switch (dirtyBit)
        {
            case gl::Framebuffer::DIRTY_BIT_DEPTH_ATTACHMENT:
            case gl::Framebuffer::DIRTY_BIT_DEPTH_BUFFER_CONTENTS:
            case gl::Framebuffer::DIRTY_BIT_STENCIL_ATTACHMENT:
            case gl::Framebuffer::DIRTY_BIT_STENCIL_BUFFER_CONTENTS:
            {
                ANGLE_TRY(mRenderTargetCache.updateDepthStencilRenderTarget(context, mState));
                dirtyDepthStencilAttachment = true;
                // Update the current depth stencil texture format let the context know if this
                // framebuffer is bound for draw
                RenderTargetWgpu *rt       = mRenderTargetCache.getDepthStencil();
                mCurrentDepthStencilFormat = (rt && rt->getImage())
                                                 ? rt->getImage()->toWgpuTextureFormat()
                                                 : WGPUTextureFormat_Undefined;
                if (binding == GL_DRAW_FRAMEBUFFER)
                {
                    contextWgpu->setDepthStencilFormat(mCurrentDepthStencilFormat);
                }

                break;
            }

            case gl::Framebuffer::DIRTY_BIT_READ_BUFFER:
                ANGLE_TRY(mRenderTargetCache.update(context, mState, dirtyBits));
                break;
            case gl::Framebuffer::DIRTY_BIT_DRAW_BUFFERS:
                // The context needs to set the render pipeline to mask out the disabled draw
                // buffers, or reset the color masks of the now-enabled draw buffers.
                contextWgpu->updatePipelineColorMasks();
                break;
            case gl::Framebuffer::DIRTY_BIT_FLIP_Y:
                // The flip changes how the GL window coordinates map to the framebuffer
                // coordinates of WebGPU (flipY()). The context needs to update the state of the
                // draw framebuffer that depends on it. This framebuffer may be synced for a read
                // while it is also the draw framebuffer, which consumes the dirty bit.
                if (GetImplAs<FramebufferWgpu>(context->getState().getDrawFramebuffer()) == this)
                {
                    contextWgpu->onDrawFramebufferFlipYChange();
                }
                break;
            case gl::Framebuffer::DIRTY_BIT_DEFAULT_WIDTH:
            case gl::Framebuffer::DIRTY_BIT_DEFAULT_HEIGHT:
            case gl::Framebuffer::DIRTY_BIT_DEFAULT_SAMPLES:
            case gl::Framebuffer::DIRTY_BIT_DEFAULT_FIXED_SAMPLE_LOCATIONS:
            case gl::Framebuffer::DIRTY_BIT_FRAMEBUFFER_SRGB_WRITE_CONTROL_MODE:
            case gl::Framebuffer::DIRTY_BIT_DEFAULT_LAYERS:
            case gl::Framebuffer::DIRTY_BIT_FOVEATION:
                break;
            default:
            {
                static_assert(gl::Framebuffer::DIRTY_BIT_COLOR_ATTACHMENT_0 == 0, "FB dirty bits");
                uint32_t colorIndexGL;
                if (dirtyBit < gl::Framebuffer::DIRTY_BIT_COLOR_ATTACHMENT_MAX)
                {
                    colorIndexGL = static_cast<uint32_t>(
                        dirtyBit - gl::Framebuffer::DIRTY_BIT_COLOR_ATTACHMENT_0);
                }
                else
                {
                    ASSERT(dirtyBit >= gl::Framebuffer::DIRTY_BIT_COLOR_BUFFER_CONTENTS_0 &&
                           dirtyBit < gl::Framebuffer::DIRTY_BIT_COLOR_BUFFER_CONTENTS_MAX);
                    colorIndexGL = static_cast<uint32_t>(
                        dirtyBit - gl::Framebuffer::DIRTY_BIT_COLOR_BUFFER_CONTENTS_0);
                }

                bool readColorTargetUpdated = false;
                ANGLE_TRY(mRenderTargetCache.updateColorRenderTarget(context, mState, colorIndexGL,
                                                                     &readColorTargetUpdated));

                // Window system framebuffer only have one color attachment and its property should
                // never change unless via DIRTY_BIT_DRAW_BUFFERS bit.
                if (!mState.isDefault())
                {
                    contextWgpu->updatePipelineColorMasks();
                }

                // Update the current color texture formats let the context know if this framebuffer
                // is bound for draw
                RenderTargetWgpu *rt = mRenderTargetCache.getColorDraw(mState, colorIndexGL);
                mCurrentColorAttachmentFormats[colorIndexGL] =
                    (rt && rt->getImage()) ? rt->getImage()->toWgpuTextureFormat()
                                           : WGPUTextureFormat_Undefined;
                if (binding == GL_DRAW_FRAMEBUFFER)
                {
                    contextWgpu->setColorAttachmentFormat(
                        colorIndexGL, mCurrentColorAttachmentFormats[colorIndexGL]);
                }

                dirtyColorAttachments.set(colorIndexGL);
                break;
            }
        }
    }

    // A draw or a clear records the updates staged for the attachments when it starts the render
    // pass, which does the clears of whole attachments with its load operations
    // (startNewRenderPass()). The render pass is ended below, so the draw starts a new one. A clear
    // with a draw records them before it (clearImpl()). A draw or a clear that records nothing,
    // such as a clear whose scissor intersects no pixel, leaves them staged, and the dirty bits are
    // consumed. So every other use of an attachment records the updates staged for it itself,
    // such as readPixels(), blit() and the copies, and doesn't rely on this sync.
    if (binding != GL_DRAW_FRAMEBUFFER ||
        (command != gl::Command::Draw && command != gl::Command::Clear))
    {
        ANGLE_TRY(
            flushAttachmentUpdates(context, dirtyColorAttachments, dirtyDepthStencilAttachment));
    }

    // Notify the ContextWgpu to update the pipeline desc or restart the renderpass
    ANGLE_TRY(contextWgpu->onFramebufferChange(this, command));

    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::getSamplePosition(const gl::Context *context,
                                                 size_t index,
                                                 GLfloat *xy) const
{
    return angle::Result::Continue;
}

RenderTargetWgpu *FramebufferWgpu::getReadPixelsRenderTarget() const
{
    return mRenderTargetCache.getColorRead(mState);
}

angle::Result FramebufferWgpu::flushOneColorAttachmentUpdate(const gl::Context *context,
                                                             uint32_t colorIndexGL)
{
    ContextWgpu *contextWgpu           = GetImplAs<ContextWgpu>(context);
    RenderTargetWgpu *drawRenderTarget = nullptr;
    RenderTargetWgpu *readRenderTarget = nullptr;

    drawRenderTarget = mRenderTargetCache.getColorDraw(mState, colorIndexGL);
    if (drawRenderTarget)
    {
        ANGLE_TRY(drawRenderTarget->flushImageStagedUpdates(contextWgpu));
    }

    if (mState.getReadBufferState() != GL_NONE && mState.getReadIndex() == colorIndexGL)
    {
        readRenderTarget = mRenderTargetCache.getColorRead(mState);
        if (readRenderTarget && readRenderTarget != drawRenderTarget)
        {
            ANGLE_TRY(readRenderTarget->flushImageStagedUpdates(contextWgpu));
        }
    }

    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::flushAttachmentUpdates(const gl::Context *context,
                                                      gl::DrawBufferMask dirtyColorAttachments,
                                                      bool dirtyDepthStencilAttachment)
{
    for (size_t colorIndexGL : dirtyColorAttachments)
    {
        ANGLE_TRY(flushOneColorAttachmentUpdate(context, static_cast<uint32_t>(colorIndexGL)));
    }

    ContextWgpu *contextWgpu         = GetImplAs<ContextWgpu>(context);
    RenderTargetWgpu *depthStencilRt = mRenderTargetCache.getDepthStencil();

    if (depthStencilRt && dirtyDepthStencilAttachment)
    {
        ANGLE_TRY(depthStencilRt->flushImageStagedUpdates(contextWgpu));
    }

    return angle::Result::Continue;
}

bool FramebufferWgpu::hasAttachmentStagedUpdates() const
{
    for (size_t colorIndexGL : mState.getColorAttachmentsMask())
    {
        if (mRenderTargetCache.getColorDraw(mState, colorIndexGL)->hasImageStagedUpdates())
        {
            return true;
        }
    }
    RenderTargetWgpu *depthStencil = mRenderTargetCache.getDepthStencil();
    return depthStencil && depthStencil->hasImageStagedUpdates();
}

angle::Result FramebufferWgpu::startNewRenderPass(ContextWgpu *contextWgpu)
{
    ANGLE_TRY(contextWgpu->endRenderPass(webgpu::RenderPassClosureReason::NewRenderPass));

    webgpu::PackedRenderPassDescriptor newRenderPass = createRenderPassDesc();
    ANGLE_TRY(flushAttachmentUpdatesForRenderPass(contextWgpu, &newRenderPass));
    ANGLE_TRY(contextWgpu->startRenderPass(newRenderPass));

    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::flushAttachmentUpdatesForRenderPass(
    ContextWgpu *contextWgpu,
    webgpu::PackedRenderPassDescriptor *renderPassDesc)
{
    // Record the updates staged for the attachments before the render pass. When all the updates of
    // an attachment are clears of the whole attachment, such as its robust resource initialization,
    // the render pass does the last one with its load operations instead.
    size_t colorAttachmentIndex = 0;
    for (size_t colorIndexGL : mState.getColorAttachmentsMask())
    {
        RenderTargetWgpu *renderTarget = mRenderTargetCache.getColorDraw(mState, colorIndexGL);
        std::optional<webgpu::ClearUpdate> loadOpClear;
        ANGLE_TRY(renderTarget->flushImageStagedUpdatesForRenderPass(
            contextWgpu, /*renderPassHasDepth=*/false, /*renderPassHasStencil=*/false,
            &loadOpClear));
        if (loadOpClear.has_value())
        {
            webgpu::PackedRenderPassColorAttachment &colorAttachment =
                renderPassDesc->colorAttachments[colorAttachmentIndex];
            colorAttachment.loadOp     = WGPULoadOp_Clear;
            colorAttachment.clearValue = loadOpClear->clearValues.clearColor;
        }
        ++colorAttachmentIndex;
    }
    if (RenderTargetWgpu *renderTarget = mRenderTargetCache.getDepthStencil())
    {
        // The depth and stencil aspects load separately. An aspect that the clear doesn't clear
        // keeps its load operation.
        std::optional<webgpu::ClearUpdate> loadOpClear;
        ANGLE_TRY(renderTarget->flushImageStagedUpdatesForRenderPass(
            contextWgpu, mState.hasDepth(), mState.hasStencil(), &loadOpClear));

        ASSERT(renderPassDesc->depthStencilAttachment.has_value());
        webgpu::PackedRenderPassDepthStencilAttachment &dsAttachment =
            renderPassDesc->depthStencilAttachment.value();
        if (loadOpClear.has_value() && loadOpClear->hasDepth)
        {
            ASSERT(mState.hasDepth());
            dsAttachment.depthLoadOp     = WGPULoadOp_Clear;
            dsAttachment.depthClearValue = loadOpClear->clearValues.depthValue;
        }
        if (loadOpClear.has_value() && loadOpClear->hasStencil)
        {
            ASSERT(mState.hasStencil());
            dsAttachment.stencilLoadOp     = WGPULoadOp_Clear;
            dsAttachment.stencilClearValue = loadOpClear->clearValues.stencilValue;
        }
    }

    return angle::Result::Continue;
}

webgpu::PackedRenderPassDescriptor FramebufferWgpu::createRenderPassDesc() const
{
    webgpu::PackedRenderPassDescriptor newRenderPass;
    for (size_t colorIndexGL : mState.getColorAttachmentsMask())
    {
        webgpu::PackedRenderPassColorAttachment colorAttachment;
        colorAttachment.view =
            mRenderTargetCache.getColorDraw(mState, colorIndexGL)->getTextureView();
        colorAttachment.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
        colorAttachment.storeOp    = WGPUStoreOp_Store;
        colorAttachment.loadOp     = WGPULoadOp_Load;

        newRenderPass.colorAttachments.push_back(colorAttachment);
    }
    if (mRenderTargetCache.getDepthStencil())
    {
        webgpu::PackedRenderPassDepthStencilAttachment dsAttachment =
            webgpu::CreateNewDepthStencilAttachment(
                mRenderTargetCache.getDepthStencil()->getTextureView(), mState.hasDepth(),
                mState.hasStencil());

        newRenderPass.depthStencilAttachment = dsAttachment;
    }

    return newRenderPass;
}

gl::Rectangle FramebufferWgpu::getReadArea(const gl::Context *context,
                                           const gl::Rectangle &glArea) const
{
    RenderTargetWgpu *readRT = getReadPixelsRenderTarget();
    if (!readRT)
    {
        readRT = mRenderTargetCache.getDepthStencil();
    }
    ASSERT(readRT);
    gl::Rectangle flippedArea = glArea;
    if (flipY())
    {
        flippedArea.y = readRT->getImage()->getLevelSize(readRT->getLevelIndex()).height -
                        flippedArea.y - flippedArea.height;
    }

    return flippedArea;
}

bool FramebufferWgpu::formatsAndSizesMatchForDirectCopy(const gl::Context *context,
                                                        const FramebufferWgpu *readFramebuffer,
                                                        RenderTargetWgpu *readRenderTarget,
                                                        RenderTargetWgpu *drawRenderTarget,
                                                        const gl::Rectangle &sourceArea,
                                                        const gl::Rectangle &destArea) const
{
    bool isScissorEnabled = context->getState().isScissorTestEnabled();
    bool scissorMatches = !isScissorEnabled || context->getState().getScissor().encloses(destArea);
    bool geometryMatches =
        sourceArea.width == destArea.width && sourceArea.height == destArea.height;
    bool flipsMatch = readFramebuffer->flipY() == flipY();

    webgpu::ImageHelper *srcImage = readRenderTarget->getImage();
    webgpu::ImageHelper *dstImage = drawRenderTarget->getImage();

    WGPUTextureFormat wgpuFormat = srcImage->toWgpuTextureFormat();
    if (wgpuFormat == WGPUTextureFormat_Depth24Plus ||
        wgpuFormat == WGPUTextureFormat_Depth24PlusStencil8)
    {
        return false;
    }

    bool formatsMatch      = srcImage->getActualFormatID() == dstImage->getActualFormatID();
    bool srcIsMultisampled = srcImage->getSamples() > 1;

    WGPUExtent3D srcLevelSize =
        srcImage->getLevelSize(srcImage->toWgpuLevel(readRenderTarget->getGlLevel()));
    WGPUExtent3D dstLevelSize =
        dstImage->getLevelSize(dstImage->toWgpuLevel(drawRenderTarget->getGlLevel()));

    auto isWithinBounds = [](const gl::Rectangle &rect, const WGPUExtent3D &size) {
        return rect.x >= 0 && rect.y >= 0 && rect.width >= 0 && rect.height >= 0 &&
               static_cast<uint32_t>(rect.x + rect.width) <= size.width &&
               static_cast<uint32_t>(rect.y + rect.height) <= size.height;
    };

    bool boundsMatch =
        isWithinBounds(sourceArea, srcLevelSize) && isWithinBounds(destArea, dstLevelSize);

    return scissorMatches && geometryMatches && flipsMatch && formatsMatch && !srcIsMultisampled &&
           boundsMatch;
}

angle::Result FramebufferWgpu::blitWithDirectCopy(ContextWgpu *contextWgpu,
                                                  RenderTargetWgpu *readRenderTarget,
                                                  RenderTargetWgpu *drawRenderTarget,
                                                  const gl::Rectangle &sourceArea,
                                                  const gl::Rectangle &destArea,
                                                  bool srcFlipY,
                                                  bool dstFlipY,
                                                  WGPUTextureAspect aspect)
{
    webgpu::ImageHelper *srcImage;
    webgpu::ImageHelper *dstImage;
    WGPUExtent3D srcLevelSize;
    WGPUExtent3D dstLevelSize;

    ANGLE_TRY(getBlitImageAndSize(contextWgpu, readRenderTarget, &srcImage, &srcLevelSize));
    ANGLE_TRY(getBlitImageAndSize(contextWgpu, drawRenderTarget, &dstImage, &dstLevelSize));

    gl::Box sourceBox(sourceArea.x, sourceArea.y, 0, sourceArea.width, sourceArea.height, 1);
    if (srcFlipY)
    {
        sourceBox.y = srcLevelSize.height - sourceArea.y - sourceArea.height;
    }

    gl::Offset dstOffset(destArea.x, destArea.y, 0);
    if (dstFlipY)
    {
        dstOffset.y = dstLevelSize.height - destArea.y - destArea.height;
    }
    dstOffset.z = drawRenderTarget->getLayer();

    gl::ImageIndex dstIndex = gl::ImageIndex::Make2D(drawRenderTarget->getGlLevel().get());

    ANGLE_TRY(dstImage->CopyImage(contextWgpu, srcImage, dstIndex, dstOffset,
                                  readRenderTarget->getGlLevel(), readRenderTarget->getLayer(),
                                  sourceBox, aspect));

    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::blitWithShader(const gl::Context *context,
                                              RenderTargetWgpu *readRenderTarget,
                                              RenderTargetWgpu *drawRenderTarget,
                                              const gl::Rectangle &sourceArea,
                                              const gl::Rectangle &destArea,
                                              GLenum filter,
                                              bool srcFlipY,
                                              bool dstFlipY,
                                              WGPUTextureAspect aspect,
                                              const gl::Rectangle *scissor)
{
    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);
    webgpu::ImageHelper *srcImage;
    webgpu::ImageHelper *dstImage;
    WGPUExtent3D srcLevelSize;
    WGPUExtent3D dstLevelSize;

    ANGLE_TRY(getBlitImageAndSize(contextWgpu, readRenderTarget, &srcImage, &srcLevelSize));
    ANGLE_TRY(getBlitImageAndSize(contextWgpu, drawRenderTarget, &dstImage, &dstLevelSize));

    webgpu::TextureViewHandle dstView;
    angle::FormatID dstViewFormatID = dstImage->getActualFormatID();

    // Handle GL_FRAMEBUFFER_SRGB
    if (!context->getState().getFramebufferSRGB() && angle::Format::Get(dstViewFormatID).isSRGB)
    {
        // If sRGB is disabled but the texture is sRGB, we need to write to a linear view.
        dstViewFormatID = dstImage->getIntendedFormatID();

        ANGLE_TRY(dstImage->createTextureViewSingleLevel(
            drawRenderTarget->getGlLevel(), drawRenderTarget->getLayer(), dstView,
            WGPUTextureAspect_All, webgpu::GetWgpuTextureFormatFromFormatID(dstViewFormatID)));
    }
    else
    {
        ANGLE_TRY(dstImage->createTextureViewSingleLevel(
            drawRenderTarget->getGlLevel(), drawRenderTarget->getLayer(), dstView,
            WGPUTextureAspect_All, WGPUTextureFormat_Undefined));
    }

    const angle::Format &srcAngleFormat = angle::Format::Get(srcImage->getIntendedFormatID());

    // Fallback to regular shader-based blit
    webgpu::TextureViewHandle srcView;
    ANGLE_TRY(srcImage->createTextureViewSingleLevel(readRenderTarget->getGlLevel(),
                                                     readRenderTarget->getLayer(), srcView, aspect,
                                                     WGPUTextureFormat_Undefined));

    ANGLE_TRY(contextWgpu->getUtils()->blit(
        contextWgpu, srcView, dstView, sourceArea, destArea, srcLevelSize, dstLevelSize, filter,
        srcFlipY, dstFlipY, srcImage->getSamples(), srcAngleFormat, dstImage->getIntendedFormatID(),
        dstViewFormatID, scissor));

    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::getBlitImageAndSize(ContextWgpu *contextWgpu,
                                                   RenderTargetWgpu *renderTarget,
                                                   webgpu::ImageHelper **imageOut,
                                                   WGPUExtent3D *levelSizeOut)
{
    webgpu::ImageHelper *image = renderTarget->getImage();

    ANGLE_TRY(image->flushStagedUpdates(contextWgpu));

    *imageOut = image;

    *levelSizeOut = image->getLevelSize(image->toWgpuLevel(renderTarget->getGlLevel()));

    return angle::Result::Continue;
}

}  // namespace rx
