/*
 * Copyright (c) 2024 Apple Inc. All rights reserved.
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
#import "XRSubImage.h"

#import "APIConversions.h"
#import "Device.h"
#import "HardwareCapabilities.h"
#import "Texture.h"
#import "XRProjectionLayer.h"
#if ENABLE(WEBGPU_SWIFT)
#import "CxxBridging.h"
#import "CxxBridgingPublic.h"
#import "WebGPUSwift-Generated.h"
#import <WebGPU/WebGPU.h>
#endif

#import <wtf/CheckedArithmetic.h>
#import <wtf/StdLibExtras.h>

namespace WebGPU::Metal {

static Vector<WebGPU::TextureFormat> colorTextureViewFormats(WebGPU::TextureFormat format, const Device& device)
{
    // https://immersive-web.github.io/webxr-webgpu-binding/#create-an-xr-gpu-texture-descriptor
    if (!device.hasFeature(WebGPU::FeatureName::CoreFeaturesAndLimits))
        return { };

    switch (format) {
    case WebGPU::TextureFormat::Rgba8unorm:
        return { WebGPU::TextureFormat::Rgba8unormSRGB };
    case WebGPU::TextureFormat::Bgra8unorm:
        return { WebGPU::TextureFormat::Bgra8unormSRGB };
    default:
        return { };
    }
}

// A texture for an XR layer texture. The texture allows views in viewFormats.
static Ref<Texture> createXRTexture(id<MTLTexture> texture, ASCIILiteral label, WebGPU::TextureFormat format, Vector<WebGPU::TextureFormat>&& viewFormats, Device& device)
{
    WebGPU::TextureDescriptor descriptor {
        .label = label,
        .usage = WebGPU::TextureUsage::RenderAttachment,
        .dimension = WebGPU::TextureDimension::_2d,
        .size = {
            .width = static_cast<uint32_t>(texture.width),
            .height = static_cast<uint32_t>(texture.height),
            .depthOrArrayLayers = static_cast<uint32_t>(texture.arrayLength),
        },
        .format = format,
        .mipLevelCount = 1,
        .sampleCount = static_cast<uint32_t>(texture.sampleCount),
        .viewFormats = viewFormats.span(),
    };
    return Texture::create(texture, descriptor, WTF::move(viewFormats), device);
}

XRSubImage::XRSubImage(bool, Device& device)
    : m_device(device)
{
}

XRSubImage::XRSubImage(Device& device)
    : m_device(device)
{
}

XRSubImage::~XRSubImage() = default;

Ref<XRSubImage> Device::createXRSubImage()
{
    if (!isValid())
        return XRSubImage::createInvalid(*this);

    return XRSubImage::create(*this);
}

void XRSubImage::setLabel(String&&)
{
}

bool XRSubImage::isValid() const
{
    return true;
}

void XRSubImage::update(const XRProjectionLayer& projectionLayer)
{
    RefPtr device = m_device.get();
    if (!device)
        return;

    id<MTLTexture> colorTexture = projectionLayer.colorTexture();
    id<MTLTexture> depthTexture =  projectionLayer.depthTexture();
    size_t currentTextureIndex = projectionLayer.reusableTextureIndex();
    const std::pair<id<MTLSharedEvent>, uint64_t> emptySharedEvent { nil, 0 };
    const std::pair<id<MTLSharedEvent>, uint64_t>& sharedEvent = projectionLayer.needsDisplayP3ToLinearConversion() ? emptySharedEvent : projectionLayer.completionEvent();

    WebGPU::TextureFormat targetColorFormat = projectionLayer.colorFormat();
    std::optional<WebGPU::TextureFormat> targetDepthStencilFormat = projectionLayer.optionalDepthStencilFormat();

    m_currentTextureIndex = currentTextureIndex;
    RefPtr texture = this->currentColorTexture();
    if (!texture || texture->texture() != colorTexture) {
        if (!Texture::textureFormat(colorTexture.pixelFormat))
            return;

        Ref newTexture = createXRTexture(colorTexture, "color texture"_s, targetColorFormat, colorTextureViewFormats(targetColorFormat, *device), *device);
        newTexture->updateCompletionEvent(sharedEvent);
        newTexture->setRasterizationRateMaps(projectionLayer.rasterizationRateMaps());
        m_colorTextures.set(currentTextureIndex, WTF::move(newTexture));
    } else
        texture->updateCompletionEvent(sharedEvent);

    if (!targetDepthStencilFormat) {
        m_depthTextures.remove(currentTextureIndex);
        return;
    }

    if (texture = this->depthTexture(); !texture || texture->texture() != depthTexture) {
        auto depthFormat = Texture::textureFormat(depthTexture.pixelFormat);
#if ENABLE(WEBGPU_SWIFT)
        if (isWebGPUSwiftEnabled() && depthTexture && depthFormat) {
            if (*targetDepthStencilFormat != *depthFormat) {
                depthTexture = WebGPU::xrSubImageResolveDepthTexture(depthTexture, *targetDepthStencilFormat, *depthFormat);
                depthFormat = *targetDepthStencilFormat;
            }
        } else
#endif
        if (*targetDepthStencilFormat != depthFormat) {
            depthFormat = *targetDepthStencilFormat;
            depthTexture = [depthTexture newTextureViewWithPixelFormat:Texture::pixelFormat(*depthFormat)];
        }
        if (!depthFormat)
            return;

        m_depthTextures.set(currentTextureIndex, createXRTexture(depthTexture, "depth texture"_s, *depthFormat, { }, *device));
    }
}

Texture* XRSubImage::currentColorTexture()
{
    return m_colorTextures.get(m_currentTextureIndex);
}

RefPtr<WebGPU::Texture> XRSubImage::colorTexture()
{
    return currentColorTexture();
}

RefPtr<WebGPU::Texture> XRSubImage::depthStencilTexture()
{
    return depthTexture();
}

Texture* XRSubImage::depthTexture()
{
    return m_depthTextures.get(m_currentTextureIndex);
}

void XRSubImage::releaseTextures()
{
    m_colorTextures.clear();
    m_depthTextures.clear();
}

RefPtr<XRSubImage> XRBinding::getViewSubImage(XRProjectionLayer& projectionLayer)
{
    return device().getXRViewSubImage(projectionLayer);
}

RefPtr<WebGPU::XRSubImage> XRBinding::getViewSubImage(WebGPU::XRProjectionLayer& projectionLayer)
{
    return getViewSubImage(downcast<XRProjectionLayer>(projectionLayer));
}

} // namespace WebGPU::Metal

#pragma mark WGPU Stubs
