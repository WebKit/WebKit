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
#include <cmath>
#include <limits>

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

namespace
{

using BlitAxis     = webgpu::UtilsWgpu::BlitAxis;
using BlitGeometry = webgpu::UtilsWgpu::BlitGeometry;

// Computes one axis of a blit that writes the destination pixels [dstBegin, dstEnd) in GL window
// coordinates, in texels of the subresources, with row 0 first. Texel j of a flipped framebuffer,
// the default framebuffer, is GL's size - 1 - j, and its attachments have its size. The source
// texel of each destination texel is computed exactly in integers from the rectangles of the blit
// call if exact is set and the integers fit in the 32 bits that the shader computes them with,
// and from a float mapping otherwise.
BlitAxis GetBlitAxis(int srcStart,
                     int srcExtent,
                     int readFramebufferSize,
                     bool srcFlip,
                     int dstStart,
                     int dstExtent,
                     int drawFramebufferSize,
                     bool dstFlip,
                     int dstBegin,
                     int dstEnd,
                     bool exact)
{
    ASSERT(srcExtent != 0 && dstExtent != 0 && dstBegin < dstEnd);
    // The shader computes the quotient of the exact mapping for m < 2^16.
    constexpr int kMaxExactDstCount = 1 << 16;

    BlitAxis axis;
    axis.dstBegin = dstFlip ? drawFramebufferSize - dstEnd : dstBegin;
    axis.dstEnd   = dstFlip ? drawFramebufferSize - dstBegin : dstEnd;

    // The GL pixel of destination texel axis.dstBegin + m is g0 + m * gStep.
    const int g0    = dstFlip ? dstEnd - 1 : dstBegin;
    const int gStep = dstFlip ? -1 : 1;

    // The float mapping. The source coordinate of the center of GL pixel g is
    // srcStart + (g + 0.5 - dstStart) * srcExtent / dstExtent, and coordinate c of a flipped
    // framebuffer is readFramebufferSize - c in texels.
    const double scale         = static_cast<double>(srcExtent) / dstExtent;
    const double srcCoordinate = srcStart + (g0 + 0.5 - dstStart) * scale;
    axis.texOffset             = srcFlip ? readFramebufferSize - srcCoordinate : srcCoordinate;
    axis.texScale              = (srcFlip ? -scale : scale) * gStep;

    // The exact mapping. g0 is in the destination rectangle, so GetBlitNearestMapping() doesn't
    // overflow for rectangles that validation accepts. The source texel of g0 is in the read
    // framebuffer, so q0 fits in 32 bits, and q0 + m * a doesn't overflow for the texels that the
    // blit writes, which the shader computes in i32. d is twice the destination extent, so up to
    // 2^32 - 2, and r0 and b are less than d. The shader computes r0 + m * b, which is less than
    // 2^16 * d, in 64 bits, and the quotient exactly.
    BlitNearestMapping mapping;
    if (!exact || axis.dstEnd - axis.dstBegin > kMaxExactDstCount ||
        !GetBlitNearestMapping(srcStart, srcExtent, dstStart, dstExtent, g0, gStep, &mapping))
    {
        return axis;
    }
    int32_t q0, a;
    uint32_t r0, b, d;
    if (!angle::CheckedNumeric<int64_t>(mapping.q0).AssignIfValid(&q0) ||
        !angle::CheckedNumeric<int64_t>(mapping.a).AssignIfValid(&a) ||
        !angle::CheckedNumeric<int64_t>(mapping.r0).AssignIfValid(&r0) ||
        !angle::CheckedNumeric<int64_t>(mapping.b).AssignIfValid(&b) ||
        !angle::CheckedNumeric<int64_t>(mapping.denominator).AssignIfValid(&d))
    {
        return axis;
    }
    axis.srcBase = srcFlip ? readFramebufferSize - 1 : 0;
    axis.srcSign = srcFlip ? -1 : 1;
    axis.q0      = q0;
    axis.a       = a;
    axis.r0      = r0;
    axis.b       = b;
    axis.d       = d;
    return axis;
}

// Whether a blit maps each destination texel to the source texel at the same offset, so that it
// can be a copy. If so, *srcOriginOut is the source texel of the first destination texel that the
// blit writes.
bool IsBlitUnscaledAndUnflipped(const BlitGeometry &geometry, gl::Offset *srcOriginOut)
{
    auto getSourceOrigin = [](const BlitAxis &axis, int *srcOriginOut) {
        // The source texel of destination texel dstBegin + m is srcBase + srcSign * (q0 + m * a),
        // since b is 0, which is srcOrigin + m if a is srcSign.
        if (axis.d == 0 || axis.b != 0 || axis.a != axis.srcSign)
        {
            return false;
        }
        // The source texel of a texel that the blit writes is in the read framebuffer.
        const int64_t srcOrigin = int64_t(axis.srcBase) + int64_t(axis.srcSign) * axis.q0;
        ASSERT(srcOrigin >= 0 && srcOrigin <= std::numeric_limits<int>::max());
        if (srcOrigin < 0 || srcOrigin > std::numeric_limits<int>::max())
        {
            return false;
        }
        *srcOriginOut = static_cast<int>(srcOrigin);
        return true;
    };
    return getSourceOrigin(geometry.x, &srcOriginOut->x) &&
           getSourceOrigin(geometry.y, &srcOriginOut->y);
}

// Whether a blit that can be a copy, whose first destination texel reads source texel srcOrigin,
// writes all of a destination subresource from all of a source subresource of the same size.
bool IsBlitOfWholeSubresource(const BlitGeometry &geometry,
                              const gl::Offset &srcOrigin,
                              const WGPUExtent3D &srcLevelSize,
                              const WGPUExtent3D &dstLevelSize)
{
    return srcOrigin.x == 0 && srcOrigin.y == 0 && srcLevelSize.width == dstLevelSize.width &&
           srcLevelSize.height == dstLevelSize.height &&
           geometry.dstScissor() == gl::Rectangle(0, 0, static_cast<int>(dstLevelSize.width),
                                                  static_cast<int>(dstLevelSize.height));
}

// Only a flipped framebuffer, the default framebuffer, needs its size for the flip, and its
// attachments have its size.
void AssertFlippedLevelSize(const FramebufferWgpu *framebuffer,
                            const gl::Extents &framebufferSize,
                            const WGPUExtent3D &levelSize)
{
    ASSERT(!framebuffer->flipY() || (static_cast<int>(levelSize.width) == framebufferSize.width &&
                                     static_cast<int>(levelSize.height) == framebufferSize.height));
}

}  // namespace

FramebufferWgpu::FramebufferWgpu(const gl::FramebufferState &state) : FramebufferImpl(state)
{
    mCurrentColorAttachmentFormats.fill(WGPUTextureFormat_Undefined);
}

FramebufferWgpu::~FramebufferWgpu() {}

angle::Result FramebufferWgpu::discard(const gl::Context *context,
                                       size_t count,
                                       const GLenum *attachments)
{
    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::invalidate(const gl::Context *context,
                                          size_t count,
                                          const GLenum *attachments)
{
    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::invalidateSub(const gl::Context *context,
                                             size_t count,
                                             const GLenum *attachments,
                                             const gl::Rectangle &area)
{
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
        // Flush any deferred clears so that they do not overwrite this clearWithDraw.
        // TODO(anglebug.com/474131922): in the future this should just start a render pass for the
        // draw call to be added to.
        ANGLE_TRY(flushDeferredClears(contextWgpu));

        // If a scissor, need to flip the clearArea if this framebuffer is flipped.
        if (mFlipY)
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

    webgpu::PackedRenderPassDescriptor clearRenderPassDesc;

    for (size_t enabledDrawBuffer : clearColorBuffers)
    {
        clearRenderPassDesc.colorAttachments.push_back(webgpu::CreateNewClearColorAttachment(
            getClearColorWithCorrectAlpha(clearColorValue, enabledDrawBuffer),
            WGPU_DEPTH_SLICE_UNDEFINED,
            mRenderTargetCache.getColorDraw(mState, enabledDrawBuffer)->getTextureView()));
    }

    if (clearDepth || clearStencil)
    {
        clearRenderPassDesc.depthStencilAttachment = webgpu::CreateNewClearDepthStencilAttachment(
            clearDepthValue, clearStencilValue,
            mRenderTargetCache.getDepthStencil()->getTextureView(), clearDepth, clearStencil);
    }

    // Attempt to end a render pass if one has already been started.
    bool isActiveRenderPass =
        mCurrentRenderPassDesc != clearRenderPassDesc || contextWgpu->hasActiveRenderPass();

    if (mDeferredClears.any())
    {
        // Merge the current clear command with any deferred clears. This is to keep the clear paths
        // simpler so they only need to consider the current or the deferred clears.
        mergeClearWithDeferredClears(clearColorValue, clearColorBuffers, clearDepthValue,
                                     clearStencilValue, clearColor, clearDepth, clearStencil);
        if (isActiveRenderPass)
        {
            ANGLE_TRY(flushDeferredClears(contextWgpu));
        }
        else
        {
            for (size_t colorIndexGL : mDeferredClears.getColorMask())
            {
                RenderTargetWgpu *renderTarget =
                    mRenderTargetCache.getColorDraw(mState, colorIndexGL);
                webgpu::ClearValues deferredClearValue;
                deferredClearValue = mDeferredClears[colorIndexGL];
                renderTarget->getImage()->stageClear(renderTarget->getGlLevel(), deferredClearValue,
                                                     false, false);
            }
            if (mDeferredClears.hasDepth() || mDeferredClears.hasStencil())
            {
                webgpu::ClearValues dsClearValue = {};
                dsClearValue.depthValue          = mDeferredClears.getDepthValue();
                dsClearValue.stencilValue        = mDeferredClears.getStencilValue();
                RenderTargetWgpu *renderTarget   = mRenderTargetCache.getDepthStencil();
                renderTarget->getImage()->stageClear(renderTarget->getGlLevel(), dsClearValue,
                                                     mDeferredClears.hasDepth(),
                                                     mDeferredClears.hasStencil());
            }
            mDeferredClears.reset();
        }
        return angle::Result::Continue;
    }

    if (isActiveRenderPass)
    {
        ANGLE_TRY(contextWgpu->endRenderPass(webgpu::RenderPassClosureReason::NewRenderPass));
    }

    mCurrentRenderPassDesc = std::move(clearRenderPassDesc);
    ANGLE_TRY(contextWgpu->startRenderPass(mCurrentRenderPassDesc));
    ANGLE_TRY(contextWgpu->endRenderPass(webgpu::RenderPassClosureReason::NewRenderPass));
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

    ANGLE_TRY(flushDeferredClears(contextWgpu));

    GLuint outputSkipBytes = 0;
    PackPixelsParams params;
    ANGLE_TRY(webgpu::ImageHelper::getReadPixelsParams(contextWgpu, pack, packBuffer, format, type,
                                                       origArea, clippedArea, &params,
                                                       &outputSkipBytes));

    if (mFlipY)
    {
        params.reverseRowOrder = !params.reverseRowOrder;
    }

    // Does not handle reading from depth/stencil buffer(s).
    ASSERT(format != GL_DEPTH_COMPONENT && format != GL_STENCIL_INDEX);

    RenderTargetWgpu *readRT = getReadPixelsRenderTarget();
    uint32_t layer           = readRT->getLayer();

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

    const gl::State &glState               = context->getState();
    const gl::Framebuffer *readFramebuffer = glState.getReadFramebuffer();
    FramebufferWgpu *readFBOWgpu           = GetImplAs<FramebufferWgpu>(readFramebuffer);
    bool srcFlipY                          = readFBOWgpu->flipY();

    // Flush any deferred clears on the read and draw framebuffers.
    ANGLE_TRY(readFBOWgpu->flushDeferredClears(contextWgpu));
    ANGLE_TRY(flushDeferredClears(contextWgpu));

    if (sourceArea.width == 0 || sourceArea.height == 0 || destArea.width == 0 ||
        destArea.height == 0)
    {
        return angle::Result::Continue;
    }

    // Destination pixels whose source pixel is outside the read framebuffer are not written: the
    // OpenGL ES 3.0 specification, section 4.3.3, limits the region read to the read framebuffer
    // without changing the scaling and offset. Find the written pixels exactly. The specification
    // limits the regions to the intersection of the buffers that are transferred. This uses the
    // intersection of all the attachments of each framebuffer instead, as the Vulkan and Metal
    // backends do, which differs only if their sizes differ.
    const gl::Extents readFramebufferSize = readFramebuffer->getState().getExtents();
    const gl::Extents drawFramebufferSize = mState.getExtents();
    int dstX0, dstX1, dstY0, dstY1;
    if (!GetBlitWrittenRange(sourceArea.x, sourceArea.width, readFramebufferSize.width, destArea.x,
                             destArea.width, drawFramebufferSize.width, &dstX0, &dstX1) ||
        !GetBlitWrittenRange(sourceArea.y, sourceArea.height, readFramebufferSize.height,
                             destArea.y, destArea.height, drawFramebufferSize.height, &dstY0,
                             &dstY1) ||
        dstX0 == dstX1 || dstY0 == dstY1)
    {
        return angle::Result::Continue;
    }
    const gl::Rectangle dstArea(dstX0, dstY0, dstX1 - dstX0, dstY1 - dstY0);

    // The destination texels that the blit writes: the written range, inside the scissor.
    gl::Rectangle dstScissor;
    if (glState.isScissorTestEnabled())
    {
        if (!gl::ClipRectangle(dstArea, glState.getScissor(), &dstScissor))
        {
            return angle::Result::Continue;
        }
    }
    else
    {
        dstScissor = dstArea;
    }

    // GL_NEAREST takes the source texel of each destination texel exactly. So does GL_LINEAR in an
    // axis in which the blit doesn't scale, since section 4.3.3 says that no filtering is applied
    // if the source and destination dimensions are identical.
    auto getGeometry = [&](GLenum geometryFilter) {
        auto isExact = [geometryFilter](int srcExtent, int dstExtent) {
            return geometryFilter == GL_NEAREST ||
                   std::abs(int64_t(srcExtent)) == std::abs(int64_t(dstExtent));
        };
        BlitGeometry geometry;
        geometry.x = GetBlitAxis(sourceArea.x, sourceArea.width, readFramebufferSize.width, false,
                                 destArea.x, destArea.width, drawFramebufferSize.width, false,
                                 dstScissor.x0(), dstScissor.x1(),
                                 isExact(sourceArea.width, destArea.width));
        geometry.y = GetBlitAxis(sourceArea.y, sourceArea.height, readFramebufferSize.height,
                                 srcFlipY, destArea.y, destArea.height, drawFramebufferSize.height,
                                 flipY(), dstScissor.y0(), dstScissor.y1(),
                                 isExact(sourceArea.height, destArea.height));
        return geometry;
    };

    if (blitColor)
    {
        RenderTargetWgpu *readRenderTarget = readFBOWgpu->getReadPixelsRenderTarget();
        ASSERT(readRenderTarget);

        const BlitGeometry geometry              = getGeometry(filter);
        const gl::DrawBufferMask &drawBufferMask = mState.getEnabledDrawBuffers();
        for (size_t drawBufferIdx : drawBufferMask)
        {
            RenderTargetWgpu *drawRenderTarget =
                mRenderTargetCache.getColorDraw(mState, drawBufferIdx);
            ASSERT(drawRenderTarget);

            ANGLE_TRY(
                blitColorAttachment(context, geometry, readRenderTarget, drawRenderTarget, filter));
        }
    }

    // Depth and stencil are blitted only if both framebuffers have them.
    blitDepth   = blitDepth && readFramebuffer->getState().hasDepth() && mState.hasDepth();
    blitStencil = blitStencil && readFramebuffer->getState().hasStencil() && mState.hasStencil();
    if (blitDepth || blitStencil)
    {
        RenderTargetWgpu *readRT = readFBOWgpu->mRenderTargetCache.getDepthStencil();
        RenderTargetWgpu *drawRT = mRenderTargetCache.getDepthStencil();

        if (readRT && drawRT)
        {
            // Depth and stencil blits are GL_NEAREST.
            ANGLE_TRY(blitDepthStencilAttachment(context, getGeometry(GL_NEAREST), readRT, drawRT,
                                                 blitDepth, blitStencil));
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
                // Update the current depth stencil texture format. onFramebufferChange() lets the
                // context know if this framebuffer is bound for draw.
                RenderTargetWgpu *rt       = mRenderTargetCache.getDepthStencil();
                mCurrentDepthStencilFormat = (rt && rt->getImage())
                                                 ? rt->getImage()->toWgpuTextureFormat()
                                                 : WGPUTextureFormat_Undefined;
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

                // Update the current color texture formats. onFramebufferChange() lets the context
                // know if this framebuffer is bound for draw.
                RenderTargetWgpu *rt = mRenderTargetCache.getColorDraw(mState, colorIndexGL);
                mCurrentColorAttachmentFormats[colorIndexGL] =
                    (rt && rt->getImage()) ? rt->getImage()->toWgpuTextureFormat()
                                           : WGPUTextureFormat_Undefined;

                dirtyColorAttachments.set(colorIndexGL);
                break;
            }
        }
    }

    if (dirtyDepthStencilAttachment || dirtyColorAttachments.any())
    {
        updateCurrentSampleCount();
    }

    // Like in Vulkan, defer clears for draw framebuffer ops as well as clears to read framebuffer
    // attachments that are not taking part in a blit operation.
    ASSERT(mDeferredClears.empty());

    const bool isBlitCommand     = command >= gl::Command::Blit && command <= gl::Command::BlitAll;
    bool deferColorClears        = binding == GL_DRAW_FRAMEBUFFER;
    bool deferDepthStencilClears = binding == GL_DRAW_FRAMEBUFFER;
    if (binding == GL_READ_FRAMEBUFFER && isBlitCommand)
    {
        uint32_t blitMask =
            static_cast<uint32_t>(command) - static_cast<uint32_t>(gl::Command::Blit);
        if ((blitMask & gl::CommandBlitBufferColor) == 0)
        {
            deferColorClears = true;
        }
        if ((blitMask & (gl::CommandBlitBufferDepth | gl::CommandBlitBufferStencil)) == 0)
        {
            deferDepthStencilClears = true;
        }
    }

    ANGLE_TRY(flushAttachmentUpdates(context, dirtyColorAttachments, dirtyDepthStencilAttachment,
                                     deferColorClears, deferDepthStencilClears));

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

void FramebufferWgpu::updateCurrentSampleCount()
{
    // The front end checks that all the attachments of a complete framebuffer have the same sample
    // count.
    mCurrentSampleCount = 1;
    for (size_t colorIndexGL : mState.getColorAttachmentsMask())
    {
        RenderTargetWgpu *renderTarget = mRenderTargetCache.getColors()[colorIndexGL];
        if (renderTarget && renderTarget->getImage() && renderTarget->getImage()->isInitialized())
        {
            mCurrentSampleCount = renderTarget->getImage()->getSamples();
            return;
        }
    }
    RenderTargetWgpu *depthStencil = mRenderTargetCache.getDepthStencil();
    if (depthStencil && depthStencil->getImage() && depthStencil->getImage()->isInitialized())
    {
        mCurrentSampleCount = depthStencil->getImage()->getSamples();
    }
}

RenderTargetWgpu *FramebufferWgpu::getReadPixelsRenderTarget() const
{
    return mRenderTargetCache.getColorRead(mState);
}

void FramebufferWgpu::addNewColorAttachments(
    std::vector<webgpu::PackedRenderPassColorAttachment> newColorAttachments)
{
    if (!mNewRenderPassDesc.has_value())
    {
        mNewRenderPassDesc = webgpu::PackedRenderPassDescriptor();
    }

    for (webgpu::PackedRenderPassColorAttachment &colorAttachment : newColorAttachments)
    {
        mNewRenderPassDesc->colorAttachments.push_back(colorAttachment);
    }
}

void FramebufferWgpu::updateDepthStencilAttachment(
    webgpu::PackedRenderPassDepthStencilAttachment newRenderPassDepthStencilAttachment)
{
    if (!mNewRenderPassDesc.has_value())
    {
        mNewRenderPassDesc = webgpu::PackedRenderPassDescriptor();
    }
    mNewRenderPassDesc->depthStencilAttachment = std::move(newRenderPassDepthStencilAttachment);
}

angle::Result FramebufferWgpu::flushOneColorAttachmentUpdate(const gl::Context *context,
                                                             bool deferClears,
                                                             uint32_t colorIndexGL)
{
    ContextWgpu *contextWgpu           = GetImplAs<ContextWgpu>(context);
    RenderTargetWgpu *drawRenderTarget = nullptr;
    RenderTargetWgpu *readRenderTarget = nullptr;

    drawRenderTarget = mRenderTargetCache.getColorDraw(mState, colorIndexGL);
    if (drawRenderTarget)
    {
        if (deferClears)
        {
            ANGLE_TRY(drawRenderTarget->flushImageStagedUpdates(contextWgpu, &mDeferredClears,
                                                                colorIndexGL));
        }
        else
        {
            ANGLE_TRY(drawRenderTarget->flushImageStagedUpdates(contextWgpu, nullptr, 0));
        }
    }

    if (mState.getReadBufferState() != GL_NONE && mState.getReadIndex() == colorIndexGL)
    {
        readRenderTarget = mRenderTargetCache.getColorRead(mState);
        if (readRenderTarget && readRenderTarget != drawRenderTarget)
        {
            ANGLE_TRY(readRenderTarget->flushImageStagedUpdates(contextWgpu, nullptr, 0));
        }
    }

    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::flushAttachmentUpdates(const gl::Context *context,
                                                      gl::DrawBufferMask dirtyColorAttachments,
                                                      bool dirtyDepthStencilAttachment,
                                                      bool deferColorClears,
                                                      bool deferDepthStencilClears)
{
    for (size_t colorIndexGL : dirtyColorAttachments)
    {
        ANGLE_TRY(flushOneColorAttachmentUpdate(context, deferColorClears,
                                                static_cast<uint32_t>(colorIndexGL)));
    }

    ContextWgpu *contextWgpu         = GetImplAs<ContextWgpu>(context);
    RenderTargetWgpu *depthStencilRt = mRenderTargetCache.getDepthStencil();

    if (depthStencilRt && dirtyDepthStencilAttachment)
    {
        if (deferDepthStencilClears)
        {
            // The underlying ImageHelper will check if a clear has a stencil value and store the
            // deferred clear in the correct index.
            ANGLE_TRY(depthStencilRt->flushImageStagedUpdates(contextWgpu, &mDeferredClears,
                                                              webgpu::kUnpackedDepthIndex));
        }
        else
        {
            ANGLE_TRY(depthStencilRt->flushImageStagedUpdates(contextWgpu, nullptr, 0));
        }
    }

    // If we added any new attachments, we start a render pass to fully flush the updates.
    if (mNewRenderPassDesc.has_value())
    {
        ANGLE_TRY(startRenderPassNewAttachments(contextWgpu));
    }
    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::flushDeferredClears(ContextWgpu *contextWgpu)
{
    if (mDeferredClears.empty())
    {
        return angle::Result::Continue;
    }
    ANGLE_TRY(contextWgpu->endRenderPass(webgpu::RenderPassClosureReason::NewRenderPass));

    webgpu::PackedRenderPassDescriptor clearRenderPassDesc;
    for (size_t colorIndexGL : mState.getColorAttachmentsMask())
    {
        if (!mDeferredClears.test(colorIndexGL))
        {
            continue;
        }
        clearRenderPassDesc.colorAttachments.push_back(webgpu::CreateNewClearColorAttachment(
            mDeferredClears[colorIndexGL].clearColor, mDeferredClears[colorIndexGL].depthSlice,
            mRenderTargetCache.getColorDraw(mState, colorIndexGL)->getTextureView()));
    }
    if (mRenderTargetCache.getDepthStencil() &&
        (mDeferredClears.hasDepth() || mDeferredClears.hasStencil()))
    {
        clearRenderPassDesc.depthStencilAttachment = webgpu::CreateNewClearDepthStencilAttachment(
            mDeferredClears.getDepthValue(), mDeferredClears.getStencilValue(),
            mRenderTargetCache.getDepthStencil()->getTextureView(), !mDeferredClears.hasDepth(),
            !mDeferredClears.hasStencil());
    }

    mCurrentRenderPassDesc = std::move(clearRenderPassDesc);
    ANGLE_TRY(contextWgpu->startRenderPass(mCurrentRenderPassDesc));
    ANGLE_TRY(contextWgpu->endRenderPass(webgpu::RenderPassClosureReason::NewRenderPass));

    mDeferredClears.reset();

    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::startRenderPassNewAttachments(ContextWgpu *contextWgpu)
{
    // Flush out a render pass if there is an active one.
    ANGLE_TRY(contextWgpu->endRenderPass(webgpu::RenderPassClosureReason::NewRenderPass));

    ASSERT(mNewRenderPassDesc.has_value());
    mCurrentRenderPassDesc = std::move(mNewRenderPassDesc.value());
    mNewRenderPassDesc.reset();

    ANGLE_TRY(contextWgpu->startRenderPass(mCurrentRenderPassDesc));
    return angle::Result::Continue;
}

angle::Result FramebufferWgpu::startNewRenderPass(ContextWgpu *contextWgpu)
{
    ANGLE_TRY(contextWgpu->endRenderPass(webgpu::RenderPassClosureReason::NewRenderPass));

    webgpu::PackedRenderPassDescriptor newRenderPass;
    for (size_t colorIndexGL : mState.getColorAttachmentsMask())
    {
        webgpu::PackedRenderPassColorAttachment colorAttachment;
        colorAttachment.view =
            mRenderTargetCache.getColorDraw(mState, colorIndexGL)->getTextureView();
        colorAttachment.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
        colorAttachment.storeOp    = WGPUStoreOp_Store;

        if (mDeferredClears.test(colorIndexGL))
        {
            colorAttachment.loadOp     = WGPULoadOp_Clear;
            colorAttachment.clearValue = mDeferredClears[colorIndexGL].clearColor;
            mDeferredClears.reset(colorIndexGL);
        }
        else
        {
            colorAttachment.loadOp = WGPULoadOp_Load;
        }

        newRenderPass.colorAttachments.push_back(colorAttachment);
    }
    if (mRenderTargetCache.getDepthStencil())
    {
        webgpu::PackedRenderPassDepthStencilAttachment dsAttachment =
            webgpu::CreateNewDepthStencilAttachment(
                mRenderTargetCache.getDepthStencil()->getTextureView(), mState.hasDepth(),
                mState.hasStencil());

        if (mDeferredClears.hasDepth())
        {
            dsAttachment.depthLoadOp     = WGPULoadOp_Clear;
            dsAttachment.depthClearValue = mDeferredClears.getDepthValue();
            mDeferredClears.reset(webgpu::kUnpackedDepthIndex);
        }
        if (mDeferredClears.hasStencil())
        {
            dsAttachment.stencilLoadOp     = WGPULoadOp_Clear;
            dsAttachment.stencilClearValue = mDeferredClears.getStencilValue();
            mDeferredClears.reset(webgpu::kUnpackedStencilIndex);
        }

        newRenderPass.depthStencilAttachment = dsAttachment;
    }

    mCurrentRenderPassDesc = std::move(newRenderPass);
    ANGLE_TRY(contextWgpu->startRenderPass(mCurrentRenderPassDesc));

    return angle::Result::Continue;
}

void FramebufferWgpu::mergeClearWithDeferredClears(const gl::ColorF &clearValue,
                                                   gl::DrawBufferMask clearColorBuffers,
                                                   float depthValue,
                                                   uint32_t stencilValue,
                                                   bool clearColor,
                                                   bool clearDepth,
                                                   bool clearStencil)
{
    for (size_t enabledDrawBuffer : clearColorBuffers)
    {
        mDeferredClears.store(static_cast<uint32_t>(enabledDrawBuffer),
                              {getClearColorWithCorrectAlpha(clearValue, enabledDrawBuffer),
                               WGPU_DEPTH_SLICE_UNDEFINED, 0, 0});
    }
    if (clearDepth)
    {
        mDeferredClears.store(webgpu::kUnpackedDepthIndex,
                              {gl::ColorF(), WGPU_DEPTH_SLICE_UNDEFINED, depthValue, 0});
    }
    if (clearStencil)
    {
        mDeferredClears.store(webgpu::kUnpackedStencilIndex,
                              {gl::ColorF(), WGPU_DEPTH_SLICE_UNDEFINED, 0, stencilValue});
    }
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
    if (mFlipY)
    {
        flippedArea.y = readRT->getImage()->getLevelSize(readRT->getLevelIndex()).height -
                        flippedArea.y - flippedArea.height;
    }

    return flippedArea;
}

angle::Result FramebufferWgpu::blitColorAttachment(const gl::Context *context,
                                                   const BlitGeometry &geometry,
                                                   RenderTargetWgpu *readRenderTarget,
                                                   RenderTargetWgpu *drawRenderTarget,
                                                   GLenum filter)
{
    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);
    webgpu::ImageHelper *srcImage;
    webgpu::ImageHelper *dstImage;
    WGPUExtent3D srcLevelSize;
    WGPUExtent3D dstLevelSize;

    ANGLE_TRY(getBlitImageAndSize(contextWgpu, readRenderTarget, &srcImage, &srcLevelSize));
    ANGLE_TRY(getBlitImageAndSize(contextWgpu, drawRenderTarget, &dstImage, &dstLevelSize));

    const gl::Framebuffer *readFramebuffer = context->getState().getReadFramebuffer();
    AssertFlippedLevelSize(GetImplAs<FramebufferWgpu>(readFramebuffer),
                           readFramebuffer->getState().getExtents(), srcLevelSize);
    AssertFlippedLevelSize(this, mState.getExtents(), dstLevelSize);

    webgpu::UtilsWgpu::BlitParams params;
    params.geometry = geometry;
    params.dstSize  = dstLevelSize;
    params.filter   = filter;

    // A copy can't convert between formats. Formats without alpha may be stored in a format with
    // alpha, whose stored alpha must not be read, and in which an alpha of one must be stored, so
    // a copy into such a format would carry the source's stored alpha.
    const bool srcHasAlpha    = angle::Format::Get(srcImage->getIntendedFormatID()).alphaBits != 0;
    const bool dstHasAlpha    = angle::Format::Get(dstImage->getIntendedFormatID()).alphaBits != 0;
    const bool dstStoresAlpha = angle::Format::Get(dstImage->getActualFormatID()).alphaBits != 0;
    const bool canCopyTexels     = srcImage->getActualFormatID() == dstImage->getActualFormatID() &&
                                   (!dstStoresAlpha || (srcHasAlpha && dstHasAlpha));
    const bool srcIsMultisampled = srcImage->getSamples() > 1;
    gl::Offset srcOrigin;
    const bool isUnscaledAndUnflipped = IsBlitUnscaledAndUnflipped(geometry, &srcOrigin);
    if (canCopyTexels && !srcIsMultisampled && isUnscaledAndUnflipped)
    {
        return blitWithDirectCopy(contextWgpu, readRenderTarget, drawRenderTarget, geometry,
                                  srcOrigin, WGPUTextureAspect_All);
    }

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

    webgpu::TextureViewHandle srcView;
    ANGLE_TRY(srcImage->createTextureViewSingleLevel(
        readRenderTarget->getGlLevel(), readRenderTarget->getLayer(), srcView,
        WGPUTextureAspect_All, WGPUTextureFormat_Undefined));

    // A render pass resolves a whole multisampled image into a whole 2D image of the same size and
    // format, for the formats that WebGPU can resolve. Other resolves average the samples in a
    // draw.
    if (srcIsMultisampled && canCopyTexels && dstViewFormatID == dstImage->getActualFormatID() &&
        webgpu::IsResolveSupported(srcImage->toWgpuTextureFormat()) &&
        dstImage->getTextureDescriptor().dimension == WGPUTextureDimension_2D &&
        isUnscaledAndUnflipped &&
        IsBlitOfWholeSubresource(geometry, srcOrigin, srcLevelSize, dstLevelSize))
    {
        return contextWgpu->getUtils()->resolveColor(contextWgpu, srcView, dstView);
    }

    return contextWgpu->getUtils()->blitColor(
        contextWgpu, params, srcView, srcImage->getSamples(), srcImage->getIntendedFormatID(),
        srcImage->getActualFormatID(), dstView, dstImage->getIntendedFormatID(), dstViewFormatID);
}

angle::Result FramebufferWgpu::blitDepthStencilAttachment(const gl::Context *context,
                                                          const BlitGeometry &geometry,
                                                          RenderTargetWgpu *readRenderTarget,
                                                          RenderTargetWgpu *drawRenderTarget,
                                                          bool blitDepth,
                                                          bool blitStencil)
{
    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);
    webgpu::ImageHelper *srcImage;
    webgpu::ImageHelper *dstImage;
    WGPUExtent3D srcLevelSize;
    WGPUExtent3D dstLevelSize;

    ANGLE_TRY(getBlitImageAndSize(contextWgpu, readRenderTarget, &srcImage, &srcLevelSize));
    ANGLE_TRY(getBlitImageAndSize(contextWgpu, drawRenderTarget, &dstImage, &dstLevelSize));

    const gl::Framebuffer *readFramebuffer = context->getState().getReadFramebuffer();
    AssertFlippedLevelSize(GetImplAs<FramebufferWgpu>(readFramebuffer),
                           readFramebuffer->getState().getExtents(), srcLevelSize);
    AssertFlippedLevelSize(this, mState.getExtents(), dstLevelSize);

    // WebGPU copies depth and stencil only for whole subresources and all their aspects, and
    // doesn't copy depth24plus.
    const angle::Format &format        = angle::Format::Get(dstImage->getIntendedFormatID());
    const WGPUTextureFormat wgpuFormat = dstImage->toWgpuTextureFormat();
    gl::Offset srcOrigin;
    if (srcImage->getActualFormatID() == dstImage->getActualFormatID() &&
        srcImage->getSamples() <= 1 && wgpuFormat != WGPUTextureFormat_Depth24Plus &&
        wgpuFormat != WGPUTextureFormat_Depth24PlusStencil8 &&
        (blitDepth || format.depthBits == 0) && (blitStencil || format.stencilBits == 0) &&
        IsBlitUnscaledAndUnflipped(geometry, &srcOrigin) &&
        IsBlitOfWholeSubresource(geometry, srcOrigin, srcLevelSize, dstLevelSize))
    {
        return blitWithDirectCopy(contextWgpu, readRenderTarget, drawRenderTarget, geometry,
                                  srcOrigin, WGPUTextureAspect_All);
    }

    // Not implemented: blits within one image, which need a copy of the source, because a render
    // pass can't sample its attachment.
    const bool sameSubresource =
        srcImage == dstImage &&
        readRenderTarget->getLevelIndex() == drawRenderTarget->getLevelIndex() &&
        readRenderTarget->getLayer() == drawRenderTarget->getLayer();
    if (sameSubresource)
    {
        UNIMPLEMENTED();
        return angle::Result::Continue;
    }

    // Sample the aspects separately.
    const angle::Format &srcFormat = angle::Format::Get(srcImage->getActualFormatID());
    webgpu::TextureViewHandle srcDepthView;
    webgpu::TextureViewHandle srcStencilView;
    if (blitDepth)
    {
        ANGLE_TRY(srcImage->createTextureViewSingleLevel(
            readRenderTarget->getGlLevel(), readRenderTarget->getLayer(), srcDepthView,
            srcFormat.stencilBits > 0 ? WGPUTextureAspect_DepthOnly : WGPUTextureAspect_All,
            WGPUTextureFormat_Undefined));
    }
    if (blitStencil)
    {
        ANGLE_TRY(srcImage->createTextureViewSingleLevel(
            readRenderTarget->getGlLevel(), readRenderTarget->getLayer(), srcStencilView,
            srcFormat.depthBits > 0 ? WGPUTextureAspect_StencilOnly : WGPUTextureAspect_All,
            WGPUTextureFormat_Undefined));
    }

    webgpu::UtilsWgpu::BlitParams params;
    params.geometry = geometry;
    params.dstSize  = dstLevelSize;
    params.filter   = GL_NEAREST;
    // Multisampled sources resolve to their first sample, which the OpenGL ES 3.0 specification,
    // section 4.3.3, allows: depth resolves to a value between the minimum and maximum of the
    // samples, and stencil to the value of one sample.
    return contextWgpu->getUtils()->blitDepthStencil(
        contextWgpu, params, srcDepthView, srcStencilView, srcImage->getSamples(),
        drawRenderTarget->getTextureView(), dstImage->getActualFormatID());
}

angle::Result FramebufferWgpu::blitWithDirectCopy(ContextWgpu *contextWgpu,
                                                  RenderTargetWgpu *readRenderTarget,
                                                  RenderTargetWgpu *drawRenderTarget,
                                                  const BlitGeometry &geometry,
                                                  const gl::Offset &srcOrigin,
                                                  WGPUTextureAspect aspect)
{
    webgpu::ImageHelper *srcImage = readRenderTarget->getImage();
    webgpu::ImageHelper *dstImage = drawRenderTarget->getImage();

    // Copy the destination texels that the blit writes.
    const gl::Rectangle dstScissor = geometry.dstScissor();
    gl::Box sourceBox(srcOrigin.x, srcOrigin.y, 0, dstScissor.width, dstScissor.height, 1);
    gl::Offset dstOffset(dstScissor.x, dstScissor.y, drawRenderTarget->getLayer());

    gl::ImageIndex dstIndex = gl::ImageIndex::Make2D(drawRenderTarget->getGlLevel().get());

    ANGLE_TRY(dstImage->CopyImage(contextWgpu, srcImage, dstIndex, dstOffset,
                                  readRenderTarget->getGlLevel(), readRenderTarget->getLayer(),
                                  sourceBox, aspect));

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
