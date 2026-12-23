/*
 * Copyright (c) 2021-2023 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"
#import "TextureView.h"

#import "APIConversions.h"
#import "CommandEncoder.h"
#import "HardwareCapabilities.h"
#if ENABLE(WEBGPU_SWIFT)
#import "CxxBridging.h"
#import "CxxBridgingPublic.h"
#import "WebGPUSwift-Generated.h"
#import <WebGPU/WebGPU.h>
#endif
#import <wtf/TZoneMallocInlines.h>

namespace WebGPU::Metal {

WTF_MAKE_TZONE_ALLOCATED_IMPL(TextureView);

TextureView::TextureView(id<MTLTexture> texture, id<MTLTexture> sampledTexture, const ResolvedTextureViewDescriptor& descriptor, const std::optional<WebGPU::Extent3D>& renderExtent, Texture& parentTexture, Device& device)
    : m_texture(texture)
    , m_sampledTexture(sampledTexture)
    , m_format(descriptor.format)
    , m_dimension(descriptor.dimension)
    , m_baseMipLevel(descriptor.baseMipLevel)
    , m_mipLevelCount(descriptor.mipLevelCount)
    , m_baseArrayLayer(descriptor.baseArrayLayer)
    , m_arrayLayerCount(descriptor.arrayLayerCount)
    , m_aspect(descriptor.aspect)
    , m_usage(descriptor.usage)
    , m_hasSwizzle(!descriptor.swizzle.isIdentity())
    , m_renderExtent(renderExtent)
    , m_device(device)
    , m_parentTexture(parentTexture)
{
}

TextureView::TextureView(Texture& texture, Device& device)
    : m_device(device)
    , m_parentTexture(texture)
{
}

TextureView::~TextureView() = default;

void TextureView::setLabel(String&& label)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::textureViewSetLabel(this, label.createNSString().get());
        return;
    }
#endif
    m_texture.label = label.createNSString().get();
    m_sampledTexture.label = m_texture.label;
}

id<MTLTexture> TextureView::parentTexture() const
{
    return m_parentTexture->texture();
}

bool TextureView::previouslyCleared() const
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::textureViewPreviouslyCleared(const_cast<TextureView*>(this));
#endif
    return m_parentTexture->previouslyCleared(m_texture.parentRelativeLevel, parentRelativeSlice());
}

void TextureView::setPreviouslyCleared(uint32_t mipLevel, uint32_t slice)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::textureViewSetPreviouslyCleared(this, mipLevel, slice);
        return;
    }
#endif
    m_parentTexture->setPreviouslyCleared(m_texture.parentRelativeLevel + mipLevel, parentRelativeSlice() + slice);
}

void TextureView::setProvisionallyCleared(const CommandEncoder& commandEncoder, uint32_t mipLevel, uint32_t slice)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::textureViewSetProvisionallyCleared(this, const_cast<CommandEncoder*>(&commandEncoder), mipLevel, slice);
        return;
    }
#endif
    m_parentTexture->setProvisionallyCleared(m_texture.parentRelativeLevel + mipLevel, parentRelativeSlice() + slice, commandEncoder);
}

uint32_t TextureView::parentRelativeMipLevel() const
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::textureViewParentRelativeMipLevel(const_cast<TextureView*>(this));
#endif
    RELEASE_ASSERT(baseMipLevel() == m_texture.parentRelativeLevel);
    return m_texture.parentRelativeLevel;
}

uint32_t TextureView::parentRelativeSlice() const
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled())
        return WebGPU::textureViewParentRelativeSlice(const_cast<TextureView*>(this));
#endif
#if PLATFORM(IOS_FAMILY_SIMULATOR) && CPU(ARM64)
    // MTLSimTexture does not populate parentRelativeSlice on texture views (it always returns 0).
    return isDestroyed() ? 0 : m_baseArrayLayer;
#else
    return m_texture.parentRelativeSlice;
#endif
}

uint32_t TextureView::width() const
{
    return m_parentTexture->physicalMiplevelSpecificTextureExtent(baseMipLevel()).width;
}

uint32_t TextureView::height() const
{
    return m_parentTexture->physicalMiplevelSpecificTextureExtent(baseMipLevel()).height;
}

uint32_t TextureView::depthOrArrayLayers() const
{
    return m_parentTexture->physicalMiplevelSpecificTextureExtent(baseMipLevel()).depthOrArrayLayers;
}

OptionSet<WebGPU::TextureUsage> TextureView::usage() const
{
    // The descriptor's usage was resolved to the parent texture's usage when the view was created
    // if the view did not narrow it, so this is the set of usages the view itself allows.
    return m_usage;
}

id<MTLTexture> TextureView::texture() const
{
    return isDestroyed() ? parentTexture() : m_texture;
}

id<MTLTexture> TextureView::sampledTexture() const
{
    if (isDestroyed())
        return parentTexture();

    return m_sampledTexture ? m_sampledTexture : m_texture;
}

uint32_t TextureView::sampleCount() const
{
    return m_parentTexture->sampleCount();
}

WebGPU::TextureFormat TextureView::parentFormat() const
{
    return m_parentTexture->format();
}

WebGPU::TextureFormat TextureView::format() const
{
    return m_format.value_or(WebGPU::TextureFormat::Rgba8unorm);
}

uint32_t TextureView::parentMipLevelCount() const
{
    return m_parentTexture->mipLevelCount();
}

uint32_t TextureView::mipLevelCount() const
{
    return m_mipLevelCount;
}

uint32_t TextureView::baseMipLevel() const
{
    return m_baseMipLevel;
}

WebGPU::TextureAspect TextureView::aspect() const
{
    return m_aspect;
}

uint32_t TextureView::arrayLayerCount() const
{
    return m_arrayLayerCount;
}

uint32_t TextureView::baseArrayLayer() const
{
    return m_baseArrayLayer;
}

WebGPU::TextureViewDimension TextureView::dimension() const
{
    return m_dimension.value_or(WebGPU::TextureViewDimension::_2d);
}

bool TextureView::isDestroyed() const
{
    return m_parentTexture->isDestroyed();
}

bool TextureView::isValid() const
{
    return static_cast<bool>(m_texture);
}

void TextureView::invalidateCommandEncoders() const
{
    m_device->makeSubmitInvalidClearingEncoders(m_commandEncoders);
}

bool TextureView::trackInCommandEncoder(CommandEncoder& commandEncoder) const
{
    return commandEncoder.trackEncoderForTextureView(*this, m_commandEncoders);
}

void TextureView::destroy()
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::textureViewDestroy(this);
        return;
    }
#endif
    m_texture = protect(m_device)->placeholderTexture(format());
    m_sampledTexture = nil;
    if (!m_parentTexture->isCanvasBacking())
        m_device->makeSubmitInvalidClearingEncoders(m_commandEncoders);

    m_commandEncoders.clear();
}

void TextureView::setCommandEncoder(CommandEncoder& commandEncoder) const
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::textureViewSetCommandEncoder(const_cast<TextureView*>(this), &commandEncoder);
        return;
    }
#endif
    if (commandEncoder.trackEncoderForTextureView(*this, m_commandEncoders) || m_parentTexture->sharedEvent() || m_parentTexture->isCanvasBacking())
        m_parentTexture->setCommandEncoder(commandEncoder);
    if (isDestroyed() && !m_parentTexture->isCanvasBacking())
        commandEncoder.makeSubmitInvalid();
}

id<MTLRasterizationRateMap> TextureView::rasterizationMapForSlice(uint32_t slice) const
{
    return apiParentTexture().rasterizationMapForSlice(slice);
}

} // namespace WebGPU::Metal
