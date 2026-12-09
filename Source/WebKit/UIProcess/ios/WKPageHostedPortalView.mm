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

#import "config.h"
#import "WKPageHostedPortalView.h"

#if PLATFORM(IOS_FAMILY) && ENABLE(MODEL_CONTEXT) && HAVE(CORE_RE)

#import "Logging.h"
#import "UIKitSPI.h"
#import "WKRKEntity.h"
#import <CoreRE/CoreRE.h>
#import <UIKit/UIKit.h>
#import <WebKitAdditions/REPtr.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/RetainPtr.h>

#if __has_include(<CoreRE/CoreRE_SPI_WebKit.h>)
#include <CoreRE/CoreRE_SPI_WebKit.h>
#endif

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
#import "LayerHostingContext.h"
#import "RemoteLayerTreeInteractionRegionLayers.h"
#import <WebCore/PortalTransform.h>
#import <WebCore/WebActionDisablingCALayerDelegate.h>
#import <wtf/BlockPtr.h>
#import <wtf/HashMap.h>
#endif

#import "WebKitSwiftSoftLink.h"

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
static _UIViewSeparatedStateRequestReason const WKPortalInteractionLayerSeparatedStateRequestReason = @"PortalInteractionRegions";

struct WKPortalInteractionLayer {
    RetainPtr<UIView> guardView;
    std::unique_ptr<WebKit::LayerHostingContext> glowContext;
};
#endif

@implementation WKPageHostedPortalView {
    BOOL _useCompositedContents;
    RetainPtr<CALayer> _remoteModelLayer;
    RetainPtr<_UIRemoteView> _remoteModelView;
    RetainPtr<UIView> _containerView;
    REPtr<REEntityRef> _rootEntity;
    REPtr<REEntityRef> _containerEntity;
#if HAVE(RE_STEREO_CONTENT_SUPPORT)
    REPtr<REEntityRef> _stereoContentEntity;
    RetainPtr<CALayer> _stereoContentLayer;
#endif
#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    RetainPtr<UIView> _interactionLayersView;
    HashMap<WebCore::NodeIdentifier, WKPortalInteractionLayer> _interactionLayers;
    Vector<std::pair<WebCore::NodeIdentifier, WebKit::LayerHostingContextID>> _interactionRegionContexts;
    BlockPtr<void(const Vector<std::pair<WebCore::NodeIdentifier, WebKit::LayerHostingContextID>>&)> _interactionRegionContextsDidChangeHandler;
#endif
}

#if HAVE(RE_STEREO_CONTENT_SUPPORT)
+ (BOOL)_usesStereoContent
{
    static BOOL stereoContentEnabled = [] {
        NSString * const debugFlag = @"ModelDebugEnableStereoContent";
        id value = [[NSUserDefaults standardUserDefaults] objectForKey:debugFlag];
        BOOL stereoContentEnabled;
        if (![value isKindOfClass:NSNumber.class] && ![value isKindOfClass:NSString.class])
            stereoContentEnabled = YES;
        else
            stereoContentEnabled = [[NSUserDefaults standardUserDefaults] boolForKey:debugFlag];

        RELEASE_LOG_INFO(ModelElement, "Stereo content enabled: %d", stereoContentEnabled);
        return stereoContentEnabled;
    }();
    return stereoContentEnabled;
}
#endif

- (void)_addContainerView
{
    _containerView = adoptNS([[UIView alloc] initWithFrame:self.bounds]);
    [_containerView setAutoresizingMask:(UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight)];
    [self addSubview:_containerView.get()];
}

- (instancetype)initWithCompositedContents:(BOOL)useCompositedContents
{
    if (!(self = [super init]))
        return nil;

    _useCompositedContents = useCompositedContents;

    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=326862
    if (useCompositedContents) {
        self.layer.name = @"WebKit:PageHostedModelLayer";
        [self _addContainerView];
        return self;
    }

    CALayer *portalLayer = self.layer;
    portalLayer.name = @"WebKit:PortalLayer";
    [portalLayer setValue:@YES forKeyPath:@"separatedOptions.updates.clippingPrimitive"];
    [portalLayer setValue:@YES forKeyPath:@"separatedOptions.updates.transform"];
    [portalLayer setValue:@YES forKeyPath:@"separatedOptions.updates.collider"];
    [portalLayer setValue:@YES forKeyPath:@"separatedOptions.updates.mesh"];
    [portalLayer setValue:@YES forKeyPath:@"separatedOptions.updates.material"];
    [portalLayer setValue:@YES forKeyPath:@"separatedOptions.updates.texture"];

#if HAVE(RE_STEREO_CONTENT_SUPPORT)
    if ([WKPageHostedPortalView _usesStereoContent])
        [portalLayer setSeparatedState:kCALayerSeparatedStateTracked];
    else
#endif
    {
        [portalLayer setValue:@YES forKeyPath:@"separatedOptions.isPortal"];
        [portalLayer setSeparatedState:kCALayerSeparatedStateSeparated];
    }

    REPtr<REComponentRef> clientComponent = RECALayerGetCALayerClientComponent(portalLayer);
    if (clientComponent) {
        _rootEntity = REComponentGetEntity(clientComponent.get());
        REEntitySetName(_rootEntity.get(), "WebKit:PageHostedPortalViewEntity");
    }

#if HAVE(RE_STEREO_CONTENT_SUPPORT)
    if ([WKPageHostedPortalView _usesStereoContent]) {
        _stereoContentEntity = adoptRE(REEntityCreate());
        REEntitySetName(_stereoContentEntity.get(), "WebKit:PortalStereoContentEntity");
        REEntityAddComponentByClass(_stereoContentEntity.get(), RENetworkComponentGetComponentType());
        REPtr<REComponentRef> stereoContentComponent = REEntityGetOrAddComponentByClass(_stereoContentEntity.get(), REEmbeddedStereoContentComponentGetComponentType());
        REPtr<REComponentRef> worldRootComponent = REEntityGetOrAddComponentByClass(_stereoContentEntity.get(), REWorldRootComponentGetComponentType());
        REPtr<REComponentRef> portalCrossingComponent = REEntityGetOrAddComponentByClass(_stereoContentEntity.get(), REPortalCrossingFlagsComponentGetComponentType());
        if (stereoContentComponent && worldRootComponent && portalCrossingComponent) {
            REPtr<REWorldRootRef> worldRoot = adoptRE(RECreateWorldRoot());
            REEmbeddedStereoContentComponentSetWorldRoot(stereoContentComponent.get(), worldRoot.get());
            REWorldRootComponentSetWorldRoot(worldRootComponent.get(), worldRoot.get());
            REWorldRootComponentSetApplyToSelf(worldRootComponent.get(), false);

            const bool useFixedPerspective = [[NSUserDefaults.standardUserDefaults objectForKey:@"com.apple.re.useFixedPerspective"] boolValue];
            REEmbeddedStereoContentComponentSetUseFixedPerspective(stereoContentComponent.get(), useFixedPerspective);
            REEmbeddedStereoContentComponentSetAllowsCrossing(stereoContentComponent.get(), true);
            REEmbeddedStereoContentComponentSetIsStereo(stereoContentComponent.get(), true);
            REEmbeddedStereoContentComponentSetEnableClipping(stereoContentComponent.get(), true);

            // FIXME: https://bugs.webkit.org/show_bug.cgi?id=290950
            REEmbeddedStereoContentComponentSetLightingBlendDistance(stereoContentComponent.get(), 0.1);

            REPortalCrossingFlagsComponentSetEnabled(portalCrossingComponent.get(), false);
            REPortalCrossingFlagsComponentSetInherited(portalCrossingComponent.get(), false);

            REEntitySetParent(_stereoContentEntity.get(), _rootEntity.get());

            _stereoContentLayer = [CALayer layer];
            [_stereoContentLayer setFrame:CGRectMake(0, 0, [portalLayer frame].size.width, [portalLayer frame].size.height)];
            [_stereoContentLayer setName:@"WebKit:PortalStereoContentLayer"];
            RECALayerSetEmbeddedStereoContent(_stereoContentLayer.get(), _stereoContentEntity.get());
            [portalLayer addSublayer:_stereoContentLayer.get()];
        }
    }
#endif

    [self _addContainerView];
    CALayer *containerViewLayer = [_containerView layer];
    containerViewLayer.name = @"PortalContainerLayer";
    [containerViewLayer setValue:@NO forKeyPath:@"separatedOptions.updates.transform"];
    containerViewLayer.separatedState = kCALayerSeparatedStateTracked;
    REPtr<REComponentRef> containerViewLayerClientComponent = RECALayerGetCALayerClientComponent(containerViewLayer);
    if (containerViewLayerClientComponent) {
        _containerEntity = REComponentGetEntity(containerViewLayerClientComponent.get());
        REEntitySetName(_containerEntity.get(), "WebKit:PortalContainerEntity");

#if HAVE(RE_STEREO_CONTENT_SUPPORT)
        if ([WKPageHostedPortalView _usesStereoContent]) {
            REEntitySetParent(_containerEntity.get(), _stereoContentEntity.get());
            REEntitySubtreeAddNetworkComponentRecursive(_stereoContentEntity.get());
            RENetworkMarkEntityMetadataDirty(_stereoContentEntity.get());
        } else
#endif
        {
            REEntitySetParent(_containerEntity.get(), _rootEntity.get());
            REEntitySubtreeAddNetworkComponentRecursive(_containerEntity.get());

            // FIXME: Clipping workaround for rdar://125188888 (blocked by rdar://123516357 -> rdar://124718417).
            // containerEntity is required to add a clipping primitive that is independent from model's rootEntity.
            // Adding the primitive directly to clientComponentEntity has no visual effect.
            constexpr float clippingBoxHalfSize = 500; // meters
            REPtr<REComponentRef> clipComponent = REEntityGetOrAddComponentByClass(_containerEntity.get(), REClippingPrimitiveComponentGetComponentType());
            REClippingPrimitiveComponentSetShouldClipChildren(clipComponent.get(), true);
            REClippingPrimitiveComponentSetShouldClipSelf(clipComponent.get(), true);

            REAABB clipBounds { simd_make_float3(-clippingBoxHalfSize, -clippingBoxHalfSize, -2 * clippingBoxHalfSize),
                simd_make_float3(clippingBoxHalfSize, clippingBoxHalfSize, 0) };
            REClippingPrimitiveComponentClipToBox(clipComponent.get(), clipBounds);
        }

        RENetworkMarkEntityMetadataDirty(_rootEntity.get());
        RENetworkMarkEntityMetadataDirty(_containerEntity.get());
    }

    [self applyBackgroundColor:std::nullopt];

    return self;
}

- (void)dealloc
{
    if (_containerEntity)
        REEntityRemoveFromSceneOrParent(_containerEntity.get());
    if (_rootEntity)
        REEntityRemoveFromSceneOrParent(_rootEntity.get());
#if HAVE(RE_STEREO_CONTENT_SUPPORT)
    if (_stereoContentEntity)
        REEntityRemoveFromSceneOrParent(_stereoContentEntity.get());
#endif

    [super dealloc];
}

- (void)setPlatformModelLayer:(CALayer *)platformModelLayer
{
    if (_remoteModelLayer.get() == platformModelLayer)
        return;

    [_remoteModelLayer removeFromSuperlayer];
    _remoteModelLayer = platformModelLayer;

    if (!platformModelLayer)
        return;

    [platformModelLayer setFrame:[[_containerView layer] bounds]];
    [[_containerView layer] addSublayer:platformModelLayer];
}

- (void)hostModelWithContextID:(uint32_t)contextID processIdentifier:(pid_t)processIdentifier
{
    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=326862
    if (_useCompositedContents)
        return;

    [_remoteModelView removeFromSuperview];

    _remoteModelView = adoptNS([[_UIRemoteView alloc] initWithFrame:CGRectZero pid:processIdentifier contextID:contextID]);
    CGRect bounds = [_containerView bounds];
    [_remoteModelView setFrame:bounds];
    [_remoteModelView setAutoresizingMask:(UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight)];
    [_containerView addSubview:_remoteModelView.get()];

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    if (_interactionLayersView)
        [_containerView bringSubviewToFront:_interactionLayersView.get()];
    [self remoteModelViewGeometryDidChange];
#endif
}

- (void)updatePageScale:(CGFloat)pageScale
{
    if (!_remoteModelView)
        return;

    CATransform3D newTransform = [_remoteModelView transform3D];
    newTransform.m33 = pageScale;
    [_remoteModelView setTransform3D:newTransform];
}

- (UIView *)prepareForDragPreview
{
    if (!_remoteModelView)
        return nil;

#if PLATFORM(VISION)
    CGRect frame = [_remoteModelView frame];
    [_remoteModelView _setAssumedNoncoplanarHostedContentSize:SPSize3DMake(CGRectGetWidth(frame), CGRectGetHeight(frame), 100)];
    [self setPortalCrossing:YES];
#endif

    return _remoteModelView.get();
}

- (void)setShouldDisablePortal:(BOOL)shouldDisablePortal
{
    if (_shouldDisablePortal == shouldDisablePortal)
        return;

    _shouldDisablePortal = shouldDisablePortal;

    if (_useCompositedContents)
        return;

#if HAVE(RE_STEREO_CONTENT_SUPPORT)
    if ([WKPageHostedPortalView _usesStereoContent]) {
        if (_shouldDisablePortal) {
            REEntityRemoveFromSceneOrParent(_stereoContentEntity.get());
            [[_containerView layer] removeFromSuperlayer];
            [_stereoContentLayer removeFromSuperlayer];
            [self.layer addSublayer:[_containerView layer]];
            REEntitySetParent(_containerEntity.get(), _rootEntity.get());
        } else {
            REEntityRemoveFromSceneOrParent(_containerEntity.get());
            [[_containerView layer] removeFromSuperlayer];
            [self.layer addSublayer:_stereoContentLayer.get()];
            [_stereoContentLayer addSublayer:[_containerView layer]];
            REEntitySetParent(_stereoContentEntity.get(), _rootEntity.get());
            REEntitySetParent(_containerEntity.get(), _stereoContentEntity.get());
        }
        return;
    }
#endif

    if (_shouldDisablePortal) {
        [self.layer setValue:nil forKeyPath:@"separatedOptions.isPortal"];
        [self.layer setValue:@NO forKeyPath:@"separatedOptions.updates.clippingPrimitive"];
    } else {
        [self.layer setValue:@YES forKeyPath:@"separatedOptions.isPortal"];
        [self.layer setValue:@YES forKeyPath:@"separatedOptions.updates.clippingPrimitive"];
    }
}

- (void)applyBackgroundColor:(std::optional<WebCore::Color>)backgroundColor
{
    if (_useCompositedContents)
        return;

#if HAVE(RE_STEREO_CONTENT_SUPPORT)
    if ([WKPageHostedPortalView _usesStereoContent]) {
        ASSERT(_stereoContentEntity);

        simd_float3 clearColorComponents = simd_make_float3(1, 1, 1);

        if (backgroundColor && backgroundColor->isValid()) {
            auto opaqueColor = backgroundColor->opaqueColor();
            auto [r, g, b, a] = opaqueColor.toResolvedColorComponentsInColorSpace(WebCore::ColorSpaceName::LinearSRGB);
            clearColorComponents = simd_make_float3(r, g, b);
            RELEASE_LOG_INFO(ModelElement, "WKPageHostedPortalView applyBackgroundColor: %f, %f, %f (%@)", clearColorComponents.x, clearColorComponents.y, clearColorComponents.z, self);
        }

        REPtr<REComponentRef> stereoContentComponent = REEntityGetOrAddComponentByClass(_stereoContentEntity.get(), REEmbeddedStereoContentComponentGetComponentType());
        if (!stereoContentComponent.get()) {
            RELEASE_LOG_ERROR(ModelElement, "WKPageHostedPortalView applyBackgroundColor failed to get embedded stereo component");
            return;
        }

        REColorGamut clearColorGamut = kREColorGamutRec709;
        REEmbeddedStereoContentComponentSetClearColor(stereoContentComponent.get(), clearColorComponents, clearColorGamut);
        RENetworkMarkComponentDirty(stereoContentComponent.get());
        return;
    }
#endif

    if (!backgroundColor || !backgroundColor->isValid()) {
        [self.layer setValue:(__bridge id)CGColorGetConstantColor(kCGColorWhite) forKeyPath:@"separatedOptions.material.clearColor"];
        return;
    }

    [self.layer setValue:(__bridge id)cachedCGColor(backgroundColor->opaqueColor()).get() forKeyPath:@"separatedOptions.material.clearColor"];
}

- (void)layoutSubviews
{
    [super layoutSubviews];

    [_containerView setFrame:self.bounds];
    [_remoteModelLayer setFrame:[[_containerView layer] bounds]];

#if HAVE(RE_STEREO_CONTENT_SUPPORT)
    [_stereoContentLayer setFrame:self.bounds];
#endif

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    [self remoteModelViewGeometryDidChange];
#endif
}

- (void)setPortalCrossing:(BOOL)enabled
{
    if (_useCompositedContents)
        return;

#if HAVE(RE_STEREO_CONTENT_SUPPORT)
    if (REPtr<REComponentRef> portalCrossingComponent = REEntityGetOrAddComponentByClass(_stereoContentEntity.get(), REPortalCrossingFlagsComponentGetComponentType())) {
        REPortalCrossingFlagsComponentSetEnabled(portalCrossingComponent.get(), enabled);
        REPortalCrossingFlagsComponentSetInherited(portalCrossingComponent.get(), enabled);
        RENetworkMarkComponentDirty(portalCrossingComponent.get());
    }
#endif
}

#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)

- (void)remoteModelViewGeometryDidChange
{
    if (!_interactionLayersView)
        return;

    RetainPtr layer = [_interactionLayersView layer];
    if (RetainPtr remoteModelLayer = [_remoteModelView layer]) {
        [layer setBounds:[remoteModelLayer bounds]];
        [layer setAnchorPoint:[remoteModelLayer anchorPoint]];
        [layer setPosition:[remoteModelLayer position]];
        [layer setTransform:[remoteModelLayer transform]];
        return;
    }

    [_interactionLayersView setFrame:[_containerView bounds]];
}

static bool isValidInteractionLayer(const WebCore::PortalInteractionLayer& interactionLayer)
{
    auto& size = interactionLayer.size;
    if (!std::isfinite(size.width()) || !std::isfinite(size.height()) || size.isEmpty())
        return false;

    return interactionLayer.transform.containsOnlyFiniteValues();
}

- (void)_ensureInteractionLayersView
{
    if (_interactionLayersView)
        return;

    _interactionLayersView = adoptNS([[UIView alloc] init]);
    RetainPtr layer = [_interactionLayersView layer];
    [layer setName:@"WebKit:PortalInteractionLayers"];
    [layer setSeparatedState:kCALayerSeparatedStateTracked];
    [_containerView addSubview:_interactionLayersView.get()];
    [self remoteModelViewGeometryDidChange];
}

- (WKPortalInteractionLayer)_makeInteractionLayer
{
    [self _ensureInteractionLayersView];

    RetainPtr guardView = adoptNS([[UIView alloc] init]);
    RetainPtr guardLayer = [guardView layer];
    [guardLayer setName:@"WebKit:PortalInteractionLayer"];
    [guardLayer setAnchorPoint:CGPointZero];
    [_interactionLayersView addSubview:guardView.get()];
    [guardView _requestSeparatedState:_UIViewSeparatedStateSeparated withReason:WKPortalInteractionLayerSeparatedStateRequestReason];
    [guardLayer setHitTestsAsOpaque:YES];

    auto glowContext = WebKit::LayerHostingContext::create();
    RetainPtr glowContainer = adoptNS([[CALayer alloc] init]);
    [glowContainer setName:@"WebKit:PortalInteractionRegions"];
    [glowContainer setDelegate:[WebActionDisablingCALayerDelegate shared]];
    [glowContainer setAnchorPoint:CGPointZero];
    [glowContainer setPosition:CGPointZero];
    glowContext->setRootLayer(glowContainer.get());

    return { WTF::move(guardView), WTF::move(glowContext) };
}

- (void)setInteractionLayers:(const Vector<WebCore::PortalInteractionLayer>&)interactionLayers
{
    HashMap<WebCore::NodeIdentifier, WKPortalInteractionLayer> newInteractionLayers;
    Vector<std::pair<WebCore::NodeIdentifier, WebKit::LayerHostingContextID>> interactionRegionContexts;
    for (auto& interactionLayer : interactionLayers) {
        if (newInteractionLayers.size() >= WebCore::maximumPortalHostedLayers)
            break;

        if (!isValidInteractionLayer(interactionLayer) || newInteractionLayers.contains(interactionLayer.nodeID))
            continue;

        auto layer = _interactionLayers.take(interactionLayer.nodeID);
        if (!layer.guardView)
            layer = [self _makeInteractionLayer];

        auto size = interactionLayer.size;
        CGRect bounds = CGRectMake(0, 0, size.width(), size.height());

        RetainPtr guardLayer = [layer.guardView layer];
        [guardLayer setBounds:bounds];
        [guardLayer setPosition:CGPointZero];
        [guardLayer setTransform:interactionLayer.transform];
        WebKit::updateLayersForInteractionRegions(guardLayer.get(), interactionLayer.interactionRegions, { { }, size }, nullptr, WebKit::ShouldDrawInteractionRegionGlow::No);

        RetainPtr glowContainer = layer.glowContext->rootLayer();
        [glowContainer setBounds:bounds];
        WebKit::updateLayersForInteractionRegions(glowContainer.get(), interactionLayer.interactionRegions, { { }, size });

        interactionRegionContexts.append({ interactionLayer.nodeID, layer.glowContext->contextID() });
        newInteractionLayers.add(interactionLayer.nodeID, WTF::move(layer));
    }

    for (auto& layer : _interactionLayers.values())
        [layer.guardView removeFromSuperview];
    _interactionLayers = WTF::move(newInteractionLayers);

    if (_interactionLayers.isEmpty()) {
        [_interactionLayersView removeFromSuperview];
        _interactionLayersView = nil;
    }

    if (_interactionRegionContexts == interactionRegionContexts)
        return;

    _interactionRegionContexts = WTF::move(interactionRegionContexts);
    if (_interactionRegionContextsDidChangeHandler)
        _interactionRegionContextsDidChangeHandler(_interactionRegionContexts);
}

- (void)setInteractionRegionContextsDidChangeHandler:(void (^)(const Vector<std::pair<WebCore::NodeIdentifier, WebKit::LayerHostingContextID>>&))handler
{
    _interactionRegionContextsDidChangeHandler = makeBlockPtr(handler);
}

#endif // ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)

@end

#endif // PLATFORM(IOS_FAMILY) && ENABLE(MODEL_CONTEXT)
