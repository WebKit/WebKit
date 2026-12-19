/*
 * Copyright (C) 2013-2021 Apple Inc. All rights reserved.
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
#import "RemoteLayerBackingStorePropertiesUIProcess.h"

#import "Logging.h"
#import "RemoteLayerBackingStoreProperties.h"
#import "RemoteLayerTreeLayers.h"
#import "RemoteLayerTreeNode.h"
#import <QuartzCore/QuartzCore.h>
#import <WebCore/DynamicContentScalingTypes.h>
#import <WebCore/IOSurface.h>
#import <WebCore/ShareableBitmap.h>
#import <WebCore/WebCoreCALayerExtras.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/Borrow.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
#import "WKSeparatedImageView.h"
#endif

namespace WebKit {

using namespace WebCore;

static LayerContentsBufferInfo lookupCachedBuffer(RemoteLayerBackingStoreProperties& properties, RemoteLayerTreeNode& node)
{
    Vector<RemoteLayerTreeNode::CachedContentsBuffer> cachedBuffers = node.takeCachedContentsBuffers();

    if (!properties.frontBufferInfo())
        return { { }, false };

    cachedBuffers.removeAllMatching([&](const RemoteLayerTreeNode::CachedContentsBuffer& current) {
        auto matches = [&](const std::optional<BufferAndBackendInfo>& backendInfo) {
            if (!backendInfo || *backendInfo != current.imageBufferInfo)
                return false;
            return true;
        };
        if (matches(properties.frontBufferInfo()))
            return false;

        if (matches(properties.backBufferInfo()))
            return false;

        if (matches(properties.secondaryBackBufferInfo()))
            return false;

        return true;
    });

    LayerContentsBufferInfo result = { { }, false };
    for (auto& current : borrow(cachedBuffers)) {
        if (properties.frontBufferInfo()->resourceIdentifier == current.imageBufferInfo.resourceIdentifier) {
            result.buffer = current.buffer;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
            if (current.ioSurface->pixelFormat() == WebCore::IOSurface::Format::RGBA16F)
                result.hasExtendedDynamicRange = true;
#endif
            break;
        }
    }

    auto& bufferHandle = properties.bufferHandle();
    if (!result.buffer && bufferHandle && std::holds_alternative<MachSendRight>(*bufferHandle)) {
        if (auto surface = WebCore::IOSurface::createFromSendRight(std::get<MachSendRight>(*std::exchange(bufferHandle, std::nullopt)))) {
            result.buffer = surface->asCAIOSurfaceLayerContents();
#if ENABLE(PIXEL_FORMAT_RGBA16F)
            if (surface->pixelFormat() == WebCore::IOSurface::Format::RGBA16F)
                result.hasExtendedDynamicRange = true;
#endif
            if (surface->isVolatile())
                RELEASE_LOG_ERROR(RemoteLayerTree, "Received volatile IOSurface");
            cachedBuffers.append({ *properties.frontBufferInfo(), result.buffer, WTF::move(surface) });
        }
    }

    node.setCachedContentsBuffers(WTF::move(cachedBuffers));
    return result;
}

LayerContentsBufferInfo layerContentsBufferFromBackendHandle(ImageBufferBackendHandle&& backendHandle, bool isDelegatedDisplay)
{
    bool hasExtendedDynamicRange = false;
    RetainPtr<id> contents;
    WTF::switchOn(backendHandle,
        [&] (ShareableBitmap::Handle& handle) {
            if (auto bitmap = ShareableBitmap::create(WTF::move(handle), SharedMemory::Protection::ReadOnly)) {
                contents = bridge_id_cast(bitmap->createPlatformImage());
                hasExtendedDynamicRange = bitmap->colorSpace().usesExtendedRange();
            }
        },
        [&] (MachSendRight& machSendRight) {
            if (auto surface = WebCore::IOSurface::createFromSendRight(WTF::move(machSendRight))) {
#if ENABLE(PIXEL_FORMAT_RGBA16F)
                if (surface->pixelFormat() == WebCore::IOSurface::Format::RGBA16F) {
                    hasExtendedDynamicRange = true;
#if HAVE(SUPPORT_HDR_DISPLAY_APIS)
                    if (isDelegatedDisplay && !surface->contentEDRHeadroom())
                        surface->loadContentEDRHeadroom();
#endif
                }
#endif
                if (surface->isVolatile())
                    RELEASE_LOG_ERROR(RemoteLayerTree, "Received volatile IOSurface");
                contents = surface->asCAIOSurfaceLayerContents();
            }
        }
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
        , [&] (WebCore::DynamicContentScalingDisplayList& handle) {
            ASSERT_NOT_REACHED();
        }
#endif
    );

    return { contents, hasExtendedDynamicRange };
}

bool applyBackingStoreToNode(RemoteLayerBackingStoreProperties& properties, RemoteLayerTreeNode& node, bool replayDynamicContentScalingDisplayListsIntoBackingStore, UIView* hostingView)
{
    RetainPtr layer = node.layer();
    bool isDelegatedDisplay = !properties.frontBufferInfo();

    // FIXME: Ideally we'd just infer wantsExtendedDynamicRangeContent
    // from the format of the buffer itself.
    [layer setContentsOpaque:properties.isOpaque()];

    auto& bufferHandle = properties.bufferHandle();

#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
    if (hostingView && [hostingView isKindOfClass:[WKSeparatedImageView class]]) {
        if (bufferHandle) {
            auto machSendRight = std::get<MachSendRight>(WTF::move(*bufferHandle));
            auto surface = WebCore::IOSurface::createFromSendRight(WTF::move(machSendRight));
            if (surface) {
                [(WKSeparatedImageView *)hostingView setSurface:surface->surface()];
                return true;
            }
        }
        [(WKSeparatedImageView *)hostingView setSurface:nil];
        return false;
    }
#endif

    LayerContentsBufferInfo bufferInfo = lookupCachedBuffer(properties, node);
    // bufferHandle can be unset here if IPC with the GPU process timed out.
    if (!bufferInfo.buffer && bufferHandle)
        bufferInfo = layerContentsBufferFromBackendHandle(WTF::move(*bufferHandle), isDelegatedDisplay);

    if (!bufferInfo.buffer) {
        [layer _web_clearContents];
        return false;
    }

#if HAVE(SUPPORT_HDR_DISPLAY_APIS)
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (bufferInfo.hasExtendedDynamicRange) {
        [layer setWantsExtendedDynamicRangeContent:true];
        // Delegated contents set headroom via surface properties, not RemoteLayerBackingStore state.
        if (isDelegatedDisplay)
            [layer setContentsHeadroom:0.f];
        else
            [layer setContentsHeadroom:properties.maxRequestedEDRHeadroom()];
    } else {
        [layer setWantsExtendedDynamicRangeContent:false];
        [layer setContentsHeadroom:0.f];
    }
    ALLOW_DEPRECATED_DECLARATIONS_END
#endif

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    if (auto& displayListBufferHandle = properties.displayListBufferHandle()) {
        ASSERT([layer isKindOfClass:[WKCompositingLayer class]]);
        if (![layer isKindOfClass:[WKCompositingLayer class]])
            return false;

        [layer setDrawsAsynchronously:(properties.type() == RemoteLayerBackingStoreType::IOSurface)];

        if (!replayDynamicContentScalingDisplayListsIntoBackingStore) {
            [layer setValue:@1 forKeyPath:WKDynamicContentScalingEnabledKey];
            [layer setValue:@1 forKeyPath:WKDynamicContentScalingBifurcationEnabledKey];
            [layer setValue:@([layer contentsScale]) forKeyPath:WKDynamicContentScalingBifurcationScaleKey];
        }
        [(WKCompositingLayer *)layer.get() _setWKContents:bufferInfo.buffer.get() withDisplayList:WTF::move(*displayListBufferHandle) replayForTesting:replayDynamicContentScalingDisplayListsIntoBackingStore];
        return true;
    } else
        [layer _web_clearDynamicContentScalingDisplayListIfNeeded];
#else
    UNUSED_PARAM(replayDynamicContentScalingDisplayListsIntoBackingStore);
#endif

    [layer setContents:bufferInfo.buffer.get()];
    if ([CALayer instancesRespondToSelector:@selector(contentsDirtyRect)]) {
        if (auto paintedRect = properties.paintedRect()) {
            FloatRect painted = *paintedRect;
            painted.scale([layer contentsScale]);

            // Most of the time layer.contentsDirtyRect should be the null rect, since CA clears this on every commit,
            // but in some scenarios we don't get a CA commit for every remote layer tree transaction.
            auto existingDirtyRect = [layer contentsDirtyRect];
            if (CGRectIsNull(existingDirtyRect))
                [layer setContentsDirtyRect:painted];
            else
                [layer setContentsDirtyRect:CGRectUnion(existingDirtyRect, painted)];
        }
    }
    return true;
}

} // namespace WebKit
