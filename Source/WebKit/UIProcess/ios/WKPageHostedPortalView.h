/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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

#if PLATFORM(IOS_FAMILY) && ENABLE(MODEL_PROCESS)

#import "RemoteLayerTreeViews.h"
#import <WebCore/Color.h>
#import <wtf/Forward.h>

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
#import <WebCore/NodeIdentifier.h>

namespace WebCore {
struct PortalInteractionLayer;
}

namespace WebKit {
using LayerHostingContextID = uint32_t;
}
#endif

NS_ASSUME_NONNULL_BEGIN

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
@interface WKPortalInteractionLayersView : UIView
@property (nonatomic, readonly) BOOL hasInteractionLayers;
- (void)setInteractionLayers:(const Vector<WebCore::PortalInteractionLayer>&)interactionLayers;
- (void)setInteractionRegionContextsDidChangeHandler:(nullable void (^)(const Vector<std::pair<WebCore::NodeIdentifier, WebKit::LayerHostingContextID>>&))handler;
@end
#endif

@interface WKPageHostedPortalView : WKCompositingView

@property (nonatomic, retain) UIView *remoteModelView;
@property (nonatomic) BOOL shouldDisablePortal;
- (void)applyBackgroundColor:(std::optional<WebCore::Color>)backgroundColor;
- (void)setPortalCrossing:(BOOL)enabled;

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
- (void)remoteModelViewGeometryDidChange;
- (void)setInteractionLayers:(const Vector<WebCore::PortalInteractionLayer>&)interactionLayers;
- (void)setInteractionRegionContextsDidChangeHandler:(void (^)(const Vector<std::pair<WebCore::NodeIdentifier, WebKit::LayerHostingContextID>>&))handler;
#endif

@end

NS_ASSUME_NONNULL_END

#endif // PLATFORM(IOS_FAMILY) && ENABLE(MODEL_PROCESS)
