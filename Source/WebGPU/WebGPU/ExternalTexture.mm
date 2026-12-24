/*
 * Copyright (c) 2023 Apple Inc. All rights reserved.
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
#import "ExternalTexture.h"

#import "APIConversions.h"
#import "Device.h"
#import "HardwareCapabilities.h"
#import "TextureView.h"
#if ENABLE(WEBGPU_SWIFT)
#import "CxxBridging.h"
#import "CxxBridgingPublic.h"
#import "WebGPUSwift-Generated.h"
#import <WebGPU/WebGPU.h>
#endif
#import <wtf/CheckedArithmetic.h>
#import <wtf/MathExtras.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/spi/cocoa/IOSurfaceSPI.h>

namespace WebGPU::Metal {

RefPtr<WebGPU::ExternalTexture> Device::importExternalTexture(const WebGPU::ExternalTextureDescriptor& descriptor)
{
    if (!isValid())
        return ExternalTexture::createInvalid(*this);

    // The external texture keeps the C API color space, which the pixel buffer conversions take.
    return ExternalTexture::create(descriptor.pixelBuffer.get(), descriptor.colorSpace, descriptor.linearHDRHeadroom, simd::uint2 { descriptor.visibleSize.width, descriptor.visibleSize.height }, *this);
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(ExternalTexture);

static void setPixelBufferOwnershipIdentity(CVPixelBufferRef pixelBuffer, Device& device)
{
#if HAVE(IOSURFACE_SET_OWNERSHIP_IDENTITY) && HAVE(TASK_IDENTITY_TOKEN)
    if (RetainPtr ioSurface = CVPixelBufferGetIOSurface(pixelBuffer)) {
        if (auto optionalWebProcessID = device.webProcessID()) {
            if (auto webProcessID = optionalWebProcessID->sendRight())
                IOSurfaceSetOwnershipIdentity(ioSurface.get(), webProcessID, kIOSurfaceMemoryLedgerTagGraphics, 0);
        }
    }
#else
    UNUSED_PARAM(pixelBuffer);
    UNUSED_PARAM(device);
#endif
}

ExternalTexture::ExternalTexture(CVPixelBufferRef pixelBuffer, WebGPU::PredefinedColorSpace colorSpace, float linearHDRHeadroom, simd::uint2 visibleSize, Device& device)
    : m_pixelBuffer(pixelBuffer)
    , m_colorSpace(colorSpace)
    , m_linearHDRHeadroom(linearHDRHeadroom)
    , m_visibleSize(visibleSize)
    , m_device(device)
{
    setPixelBufferOwnershipIdentity(pixelBuffer, device);
}

ExternalTexture::ExternalTexture(Device& device)
    : m_device(device)
{
}

bool ExternalTexture::isValid() const
{
    return m_pixelBuffer.get() || m_destroyed;
}

ExternalTexture::~ExternalTexture() = default;

void ExternalTexture::destroy()
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::externalTextureDestroy(this);
        return;
    }
#endif
    m_pixelBuffer = nil;
    m_destroyed = true;
    m_device->makeSubmitInvalidClearingEncoders(m_commandEncoders);
}

void ExternalTexture::undestroy()
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::externalTextureUndestroy(this);
        return;
    }
#endif
    if (!m_destroyed)
        return;

    m_device->makeSubmitInvalidClearingEncoders(m_commandEncoders);
    m_destroyed = false;
}

void ExternalTexture::invalidateCommandEncoders() const
{
    m_device->makeSubmitInvalidClearingEncoders(m_commandEncoders);
}

void ExternalTexture::trackInCommandEncoder(CommandEncoder& commandEncoder) const
{
    commandEncoder.trackEncoderForExternalTexture(*this, m_commandEncoders);
}

void ExternalTexture::setCommandEncoder(CommandEncoder& commandEncoder) const
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::externalTextureSetCommandEncoder(const_cast<ExternalTexture*>(this), &commandEncoder);
        return;
    }
#endif
    commandEncoder.trackEncoderForExternalTexture(*this, m_commandEncoders);
    commandEncoder.addTexture(m_texture0);
    commandEncoder.addTexture(m_texture1);
    if (isDestroyed())
        commandEncoder.makeSubmitInvalid();
}

void ExternalTexture::updateExternalTextures(id<MTLTexture> texture0, id<MTLTexture> texture1)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::externalTextureUpdateExternalTextures(this, texture0, texture1);
        return;
    }
#endif
    m_texture0 = texture0;
    m_texture1 = texture1;
}

bool ExternalTexture::isDestroyed() const
{
    return m_destroyed;
}

void ExternalTexture::update(CVPixelBufferRef pixelBuffer)
{
    setPixelBufferOwnershipIdentity(pixelBuffer, protect(m_device));
#if ENABLE(WEBGPU_SWIFT)
    if (isWebGPUSwiftEnabled()) {
        WebGPU::externalTextureApplyUpdatedPixelBuffer(this, pixelBuffer);
        return;
    }
#endif
    m_pixelBuffer = pixelBuffer;
    if (m_destroyed)
        m_device->makeSubmitInvalidClearingEncoders(m_commandEncoders);
    m_destroyed = false;
}

size_t ExternalTexture::openCommandEncoderCount() const
{
    return CommandEncoder::computeSize(m_commandEncoders, m_device.get());
}

} // namespace WebGPU::Metal
