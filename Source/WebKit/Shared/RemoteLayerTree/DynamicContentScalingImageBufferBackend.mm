/*
 * Copyright (C) 2021-2022 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"
#import "DynamicContentScalingImageBufferBackend.h"

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)

#import "Logging.h"
#import <WebCore/DynamicContentScalingCommandsContext.h>
#import <WebCore/DynamicContentScalingDisplayList.h>
#import <WebCore/DynamicContentScalingResourceCache.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/PixelBuffer.h>
#import <WebCore/SharedMemory.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/MachSendRight.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/text/StringConcatenate.h>

template<> struct WTF::CFTypeTrait<CAMachPortRef> {
    static inline CFTypeID typeID(void) { return CAMachPortGetTypeID(); }
};

namespace WebKit {

using namespace WebCore;

static CFDictionaryRef makeContextOptions(const WebCore::ColorSpace& colorSpace)
{
    RetainPtr platformColorSpace = colorSpace.platformColorSpace();
    if (!platformColorSpace)
        return nil;
    return (CFDictionaryRef)@{
        @"colorspace" : (id)platformColorSpace.get()
    };
}

class GraphicsContextDynamicContentScaling : public WebCore::GraphicsContextCG {
public:
    GraphicsContextDynamicContentScaling(const WebCore::IntSize& backendSize, const WebCore::ColorSpace& colorSpace, WebCore::RenderingMode renderingMode)
        : GraphicsContextCG(createDynamicContentScalingCommandsContext(backendSize, makeContextOptions(colorSpace)).autorelease(), GraphicsContextCG::Unknown, renderingMode)
    {
    }

    bool canUseShadowBlur() const final { return false; }
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(DynamicContentScalingImageBufferBackend);

std::unique_ptr<DynamicContentScalingImageBufferBackend> DynamicContentScalingImageBufferBackend::create(const WebCore::ImageBufferParameters& parameters, const WebCore::ImageBufferCreationContext& creationContext)
{
    if (parameters.backendSize().isEmpty())
        return nullptr;

    return std::unique_ptr<DynamicContentScalingImageBufferBackend>(new DynamicContentScalingImageBufferBackend(parameters, creationContext, WebCore::RenderingMode::Unaccelerated));
}

DynamicContentScalingImageBufferBackend::DynamicContentScalingImageBufferBackend(const WebCore::ImageBufferParameters& parameters, const WebCore::ImageBufferCreationContext& creationContext, WebCore::RenderingMode renderingMode)
    : ImageBufferCGBackend { parameters }
    , m_resourceCache(creationContext.dynamicContentScalingResourceCache)
    , m_renderingMode(renderingMode)
{
    // FIXME: We should make callers always specify a cache and have an assertion here instead
    // of making a temporary one. RemoteLayerBackingStore currently does not.
    if (!m_resourceCache)
        lazyInitialize(m_resourceCache, DynamicContentScalingResourceCache::create());
}

DynamicContentScalingImageBufferBackend::~DynamicContentScalingImageBufferBackend() = default;

std::optional<ImageBufferBackendHandle> DynamicContentScalingImageBufferBackend::createBackendHandle(WebCore::SharedMemory::Protection) const
{
    if (auto list = displayList())
        return WTF::move(*list);
    return std::nullopt;
}

std::optional<DynamicContentScalingDisplayList> DynamicContentScalingImageBufferBackend::displayList() const
{
    if (!m_context)
        return std::nullopt;

    RetainPtr<NSDictionary> options;
    RetainPtr<NSMutableArray> ports;
    if (m_resourceCache) {
        ports = adoptNS([[NSMutableArray alloc] init]);
        options = @{
            @"ports": ports.get(),
            @"cache": m_resourceCache.get()
        };
    }

    auto data = copyDynamicContentScalingCommandsEncodedData(m_context->platformContext(), bridge_cast(options.get()));
    ASSERT(data);

    Vector<MachSendRight> sendRights;
    if (m_resourceCache) {
        sendRights = makeVector(ports.get(), [] (CFTypeRef port) -> std::optional<MachSendRight> {
            // We `create` instead of `adopt` because CAMachPort has no API to leak its reference.
            return { MachSendRight::create(CAMachPortGetPort(checked_cf_cast<CAMachPortRef>(port))) };
        });
    }

    return WebCore::DynamicContentScalingDisplayList { WebCore::SharedBuffer::create(data.get()), WTF::move(sendRights) };
}

WebCore::GraphicsContext& DynamicContentScalingImageBufferBackend::context()
{
    if (!m_context) {
        m_context = makeUnique<GraphicsContextDynamicContentScaling>(size(), colorSpace(), m_renderingMode);
        applyBaseTransform(*m_context);
    }
    return *m_context;
}

unsigned DynamicContentScalingImageBufferBackend::bytesPerRow() const
{
    return calculateBytesPerRow(size(), pixelFormat());
}

void DynamicContentScalingImageBufferBackend::releaseGraphicsContext()
{
    m_context = nullptr;
}

bool DynamicContentScalingImageBufferBackend::canMapBackingStore() const
{
    return false;
}

RefPtr<WebCore::NativeImage> DynamicContentScalingImageBufferBackend::copyNativeImage()
{
    ASSERT_NOT_REACHED();
    return nullptr;
}

RefPtr<WebCore::NativeImage> DynamicContentScalingImageBufferBackend::createNativeImageReference()
{
    ASSERT_NOT_REACHED();
    return nullptr;
}

void DynamicContentScalingImageBufferBackend::getPixelBuffer(const WebCore::IntRect&, WebCore::PixelBuffer&)
{
    ASSERT_NOT_REACHED();
}

void DynamicContentScalingImageBufferBackend::putPixelBuffer(const WebCore::PixelBufferSourceView&, const WebCore::IntRect&, const WebCore::IntPoint&, WebCore::AlphaPremultiplication)
{
    ASSERT_NOT_REACHED();
}

String DynamicContentScalingImageBufferBackend::debugDescription() const
{
    TextStream stream;
    stream << "DynamicContentScalingImageBufferBackend " << this;
    return stream.release();
}

}

#endif // ENABLE(RE_DYNAMIC_CONTENT_SCALING)
