/*
 * Copyright (C) 2014-2026 Apple Inc. All rights reserved.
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
#import "WKWebViewPrivateForTesting.h"

#import "AudioSessionRoutingArbitratorProxy.h"
#import "DisplayCaptureSessionManager.h"
#import "EditingRange.h"
#import "EndowmentStateTracker.h"
#import "GPUProcessProxy.h"
#import "LogStream.h"
#import "MediaPermissionPromptCustomization.h"
#import "MediaSessionCoordinatorProxyPrivate.h"
#import "NetworkProcessProxy.h"
#import "PendingSnapshotDrawing.h"
#import "PlaybackSessionManagerProxy.h"
#import "PrintInfo.h"
#import "RemoteLayerTreeDrawingAreaProxy.h"
#import "RemoteLayerTreeNode.h"
#import "RemoteScrollingCoordinatorProxy.h"
#import "SuspendedPageProxy.h"
#import "TabCapturePicker.h"
#import "UserMediaProcessManager.h"
#import "VideoPresentationManagerProxy.h"
#import "ViewGestureController.h"
#import "ViewSnapshotStore.h"
#import "WKColorExtensionView.h"
#import "WKContentViewInteraction.h"
#import "WKPreferencesInternal.h"
#import "WKWebViewInternal.h"
#import "WebFrameProxy.h"
#import "WebPageProxy.h"
#import "WebPageProxyTesting.h"
#import "WebProcessPool.h"
#import "WebProcessProxy.h"
#import "WebViewImpl.h"
#import "WebsiteDataStore.h"
#import "_WKFrameHandleInternal.h"
#import "_WKInspectorInternal.h"
#import <WebCore/AXObjectTypes.h>
#import <WebCore/AttributedString.h>
#import <WebCore/BoxSides.h>
#import <WebCore/Color.h>
#import <WebCore/HighlightVisibility.h>
#import <WebCore/NowPlayingInfo.h>
#import <WebCore/ScrollingNodeID.h>
#import <WebCore/SharedBuffer.h>
#import <WebCore/TextIndicator.h>
#import <WebCore/ValidationBubble.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/Borrow.h>
#import <wtf/Box.h>
#import <wtf/CallbackAggregator.h>
#import <wtf/HexNumber.h>
#import <wtf/RetainPtr.h>
#import <wtf/RuntimeApplicationChecks.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#if USE(APPLE_INTERNAL_SDK)
#import <wtf/cocoa/Entitlements.h>
#import <wtf/spi/darwin/XPCSPI.h>
#endif
#import <wtf/text/MakeString.h>

#if HAVE(LIBPROC)
#include <libproc.h>
#else
extern "C" int proc_pidpath(int pid, void* buffer, uint32_t bufferSize);
#define PROC_PIDPATHINFO_MAXSIZE (4 * MAXPATHLEN)
#endif

#if PLATFORM(MAC)
#import "RemoteLayerTreeDrawingAreaProxyMac.h"
#import "WKWebViewMac.h"
#endif

#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
#import "WindowServerConnection.h"
#endif

#if PLATFORM(IOS_FAMILY)
#import "WKWebViewIOS.h"
#endif

#if ENABLE(MODEL_PROCESS)
#import "ModelProcessProxy.h"
#endif

#if ENABLE(THREADED_ANIMATIONS)
#import "RemoteAnimationStack.h"
#import "RemoteMonotonicTimeline.h"
#import "RemoteProgressBasedTimeline.h"
#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR)
@interface WKMediaSessionCoordinatorHelper : NSObject <_WKMediaSessionCoordinatorDelegate>
- (id)initWithCoordinator:(WebCore::MediaSessionCoordinatorClient*)coordinator;
- (void)seekSessionToTime:(double)time withCompletion:(void(^)(BOOL))completionHandler;
- (void)playSessionWithCompletion:(void(^)(BOOL))completionHandler;
- (void)pauseSessionWithCompletion:(void(^)(BOOL))completionHandler;
- (void)setSessionTrack:(NSString*)trackIdentifier withCompletion:(void(^)(BOOL))completionHandler;
- (void)coordinatorStateChanged:(_WKMediaSessionCoordinatorState)state;
@end
#endif

@implementation _WKMediaCapturePermissionPromptForTesting {
#if ENABLE(MEDIA_STREAM)
    RefPtr<WebKit::MediaPermissionPromptForTesting> _prompt;
#endif
}

#if ENABLE(MEDIA_STREAM)
- (instancetype)_initWithPrompt:(Ref<WebKit::MediaPermissionPromptForTesting>&&)prompt
{
    if (!(self = [super init]))
        return nil;

    _prompt = WTF::move(prompt);
    return self;
}

static RetainPtr<NSArray<NSDictionary<NSString *, NSString *> *>> devicesForTesting(const Vector<WebKit::MediaPermissionPromptForTesting::Device>& devices)
{
    return createNSArray(devices, [](auto& device) {
        return @{
            @"id": device.persistentID.createNSString(),
            @"label": device.label.createNSString()
        };
    });
}
#endif

- (NSString *)title
{
#if ENABLE(MEDIA_STREAM)
    return _prompt->title().createNSString().autorelease();
#else
    return @"";
#endif
}

- (NSString *)informativeText
{
#if ENABLE(MEDIA_STREAM)
    return nsStringNilIfNull(_prompt->informativeText()).autorelease();
#else
    return nil;
#endif
}

- (NSArray<NSString *> *)buttonTitles
{
#if ENABLE(MEDIA_STREAM)
    return createNSArray(_prompt->buttonTitles()).autorelease();
#else
    return @[ ];
#endif
}

- (BOOL)showsPreview
{
#if ENABLE(MEDIA_STREAM)
    return _prompt->showsPreview();
#else
    return NO;
#endif
}

- (NSArray<NSDictionary<NSString *, NSString *> *> *)cameras
{
#if ENABLE(MEDIA_STREAM)
    return devicesForTesting(protect(_prompt)->cameras()).autorelease();
#else
    return @[ ];
#endif
}

- (NSArray<NSDictionary<NSString *, NSString *> *> *)microphones
{
#if ENABLE(MEDIA_STREAM)
    return devicesForTesting(protect(_prompt)->microphones()).autorelease();
#else
    return @[ ];
#endif
}

- (NSString *)selectedCameraID
{
#if ENABLE(MEDIA_STREAM)
    return nsStringNilIfEmpty(protect(_prompt)->selectedCameraID()).autorelease();
#else
    return nil;
#endif
}

- (BOOL)cameraMenuEnabled
{
#if ENABLE(MEDIA_STREAM)
    return protect(_prompt)->cameraMenuEnabled();
#else
    return NO;
#endif
}

- (BOOL)microphoneMenuEnabled
{
#if ENABLE(MEDIA_STREAM)
    return protect(_prompt)->microphoneMenuEnabled();
#else
    return NO;
#endif
}

- (NSString *)selectedMicrophoneID
{
#if ENABLE(MEDIA_STREAM)
    return nsStringNilIfEmpty(protect(_prompt)->selectedMicrophoneID()).autorelease();
#else
    return nil;
#endif
}

- (NSUInteger)audioLevelUpdateCount
{
#if ENABLE(MEDIA_STREAM)
    return protect(_prompt)->audioLevelUpdateCount();
#else
    return 0;
#endif
}

- (NSUInteger)previewLayerCount
{
#if ENABLE(MEDIA_STREAM)
    return protect(_prompt)->previewLayerCount();
#else
    return 0;
#endif
}

- (BOOL)hasPreviewLayer
{
#if ENABLE(MEDIA_STREAM)
    return protect(_prompt)->hasPreviewLayer();
#else
    return NO;
#endif
}

- (void)selectCameraAtIndex:(NSUInteger)index
{
#if ENABLE(MEDIA_STREAM)
    protect(_prompt)->selectCamera(index);
#else
    UNUSED_PARAM(index);
#endif
}

- (void)selectMicrophoneAtIndex:(NSUInteger)index
{
#if ENABLE(MEDIA_STREAM)
    protect(_prompt)->selectMicrophone(index);
#else
    UNUSED_PARAM(index);
#endif
}

- (void)respondWithButtonIndex:(NSUInteger)index cameraID:(NSString *)cameraID microphoneID:(NSString *)microphoneID
{
#if ENABLE(MEDIA_STREAM)
    protect(_prompt)->respond({ .buttonIndex = index, .cameraPersistentID = cameraID, .microphonePersistentID = microphoneID });
#else
    UNUSED_PARAM(index);
    UNUSED_PARAM(cameraID);
    UNUSED_PARAM(microphoneID);
#endif
}

- (void)dismissWithoutAnswer
{
#if ENABLE(MEDIA_STREAM)
    protect(_prompt)->respond({ });
#endif
}

@end

#if PLATFORM(MAC)
@implementation _WKTabCapturePickerForTesting {
    WeakPtr<WebKit::TabCapturePicker> _picker;
}

- (instancetype)_initWithPicker:(WebKit::TabCapturePicker&)picker
{
    if (!(self = [super init]))
        return nil;

    _picker = picker;
    return self;
}

- (void)cancel
{
    if (RefPtr picker = _picker)
        picker->cancel();
}

@end
#endif // PLATFORM(MAC)

@implementation WKWebView (WKTesting)

- (_WKRectEdge)_fixedContainerEdges
{
    // FIXME: Remove once it's no longer required to maintain binary compatibility with internal clients.
    _WKRectEdge edges = _WKRectEdgeNone;
    if (_fixedContainerEdges.hasFixedEdge(WebCore::BoxSide::Bottom))
        edges |= _WKRectEdgeBottom;
    if (_fixedContainerEdges.hasFixedEdge(WebCore::BoxSide::Left))
        edges |= _WKRectEdgeLeft;
    if (_fixedContainerEdges.hasFixedEdge(WebCore::BoxSide::Right))
        edges |= _WKRectEdgeRight;
    if (_fixedContainerEdges.hasFixedEdge(WebCore::BoxSide::Top))
        edges |= _WKRectEdgeTop;
    return edges;
}

- (WebCore::CocoaColor *)_sampledBottomFixedPositionContentColor
{
    return sampledFixedPositionContentColor(_fixedContainerEdges, WebCore::BoxSide::Bottom);
}

- (WebCore::CocoaColor *)_sampledLeftFixedPositionContentColor
{
    return sampledFixedPositionContentColor(_fixedContainerEdges, WebCore::BoxSide::Left);
}

- (WebCore::CocoaColor *)_sampledRightFixedPositionContentColor
{
    return sampledFixedPositionContentColor(_fixedContainerEdges, WebCore::BoxSide::Right);
}

- (NSString *)_caLayerTreeAsTextForLayerWithID:(unsigned long long)layerID
{
    if (!layerID)
        return nil;
    RetainPtr layer = downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(protect(_page->drawingArea()))->layerWithIDForTesting({ ObjectIdentifier<WebCore::PlatformLayerIdentifierType>(layerID), _page->legacyMainFrameProcess().coreProcessIdentifier() });
    if (!layer)
        return nil;

    return [self _caLayerTreeAsTextForLayer:layer.get()];
}

- (NSString *)_caLayerTreeAsTextForLayer:(CALayer *)layer
{
    return [self _caLayerTreeAsTextForLayer:layer options:_WKCALayerTreeAsTextOptionsNone];
}

- (NSString *)_caLayerTreeAsTextForLayer:(CALayer *)layer options:(_WKCALayerTreeAsTextOptions)options
{
    TextStream ts(TextStream::LineMode::MultipleLine);

    {
        TextStream::GroupScope scope(ts);
        ts << "CALayer tree root "_s;
        if (shouldDumpLayer(layer, options))
            dumpCALayer(ts, layer, true, options);
        else
            dumpSublayers(ts, layer, options);
    }

    return ts.release().createNSString().autorelease();
}

- (NSString *)_caLayerTreeAsText
{
    return [self _caLayerTreeAsTextWithOptions:_WKCALayerTreeAsTextOptionsNone];
}

- (NSString *)_caLayerTreeAsTextWithOptions:(_WKCALayerTreeAsTextOptions)options
{
#if PLATFORM(IOS_FAMILY)
    return [self _caLayerTreeAsTextForLayer:[_contentView layer] options:options];
#else
    return [self _caLayerTreeAsTextForLayer:retainPtr(self.layer).get() options:options];
#endif
}

- (void)_enableMirrorLayerTreeForTesting:(void (^)(CALayer *))completionHandler
{
    RefPtr drawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>(_page->drawingArea());
    if (!drawingArea) {
        completionHandler(nil);
        return;
    }

    drawingArea->enableMirrorLayerTree()->whenSettled(RunLoop::mainSingleton(), [completionHandler = makeBlockPtr(completionHandler)](auto&& result) {
        completionHandler(result ? result->layer.get() : nil);
    });
}

- (void)_mirrorLayerWasParentedForTesting
{
    if (RefPtr drawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>(_page->drawingArea()))
        drawingArea->mirrorLayerWasParented();
}

- (void)_disableMirrorLayerTreeForTesting
{
    if (RefPtr drawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>(_page->drawingArea()))
        drawingArea->disableMirrorLayerTree();
}

static bool shouldDumpLayer(CALayer *layer, _WKCALayerTreeAsTextOptions options)
{
    return !(options & _WKCALayerTreeAsTextOptionsRemoteLayersOnly) || WebKit::RemoteLayerTreeNode::forCALayer(layer);
}

static void collectSublayersToDump(CALayer *layer, _WKCALayerTreeAsTextOptions options, Vector<RetainPtr<CALayer>>& sublayers)
{
    for (CALayer *sublayer in layer.sublayers) {
        if (shouldDumpLayer(sublayer, options))
            sublayers.append(sublayer);
        else
            collectSublayersToDump(sublayer, options, sublayers);
    }
}

static void dumpSublayers(TextStream& ts, CALayer *layer, _WKCALayerTreeAsTextOptions options)
{
    const auto sublayers = [&] {
        Vector<RetainPtr<CALayer>> sublayers;
        collectSublayersToDump(layer, options, sublayers);
        return sublayers;
    }();
    if (sublayers.isEmpty())
        return;

    TextStream::GroupScope scope(ts);
    ts << "sublayers"_s;
    for (auto& sublayer : sublayers) {
        TextStream::GroupScope scope(ts);
        dumpCALayer(ts, sublayer.get(), true, options);
    }
}

// A hosting layer can be wrapped in layers that are skipped when only dumping remote layers, like for video.
static std::optional<uint32_t> hostedContextID(CALayer *layer, _WKCALayerTreeAsTextOptions options)
{
    if ([layer isKindOfClass:CALayerHost.class])
        return checked_objc_cast<CALayerHost>(layer).contextId;

    if (!(options & _WKCALayerTreeAsTextOptionsRemoteLayersOnly))
        return std::nullopt;

    for (CALayer *sublayer in layer.sublayers) {
        if (shouldDumpLayer(sublayer, options))
            continue;
        if (auto contextID = hostedContextID(sublayer, options))
            return contextID;
    }
    return std::nullopt;
}

// Identities are only meant to compare dumps from the same run.
static String identityDescription(id object)
{
    return makeString(hex(reinterpret_cast<uintptr_t>((__bridge void*)object)));
}

static String contentsDescription(id contents)
{
    return makeString(String(NSStringFromClass([contents class])), ' ', identityDescription(contents));
}

static String transformToString(const CATransform3D& transform)
{
    return makeString('[', transform.m11, ' ', transform.m12, ' ', transform.m13, ' ', transform.m14, "] ["_s,
        transform.m21, ' ', transform.m22, ' ', transform.m23, ' ', transform.m24, "] ["_s,
        transform.m31, ' ', transform.m32, ' ', transform.m33, ' ', transform.m34, "] ["_s,
        transform.m41, ' ', transform.m42, ' ', transform.m43, ' ', transform.m44, ']');
}

static void dumpCAAnimation(TextStream& ts, CAAnimation *animation)
{
    ts.dumpProperty("class"_s, String(NSStringFromClass([animation class])));
    if (RetainPtr propertyAnimation = dynamic_objc_cast<CAPropertyAnimation>(animation))
        ts.dumpProperty("key path"_s, String([propertyAnimation keyPath]));
    ts.dumpProperty("duration"_s, makeString([animation duration]));
    if ([animation beginTime])
        ts.dumpProperty("beginTime"_s, makeString([animation beginTime]));
    if ([animation timeOffset])
        ts.dumpProperty("timeOffset"_s, makeString([animation timeOffset]));
    if ([animation speed] != 1)
        ts.dumpProperty("speed"_s, makeString([animation speed]));

    RetainPtr animationGroup = dynamic_objc_cast<CAAnimationGroup>(animation);
    if (!animationGroup)
        return;

    RetainPtr groupedAnimations = [animationGroup animations];
    // FIXME: Remove the suppression once https://github.com/llvm/llvm-project/pull/230818 is deployed (rdar://189710680).
    for (SUPPRESS_UNRETAINED_LOCAL CAAnimation *groupedAnimation in groupedAnimations.get()) {
        TextStream::GroupScope scope(ts);
        ts << "grouped animation"_s;
        dumpCAAnimation(ts, groupedAnimation);
    }
}

static void dumpCALayer(TextStream& ts, CALayer *layer, bool traverse, _WKCALayerTreeAsTextOptions options = _WKCALayerTreeAsTextOptionsNone)
{
    auto rectToString = [] (auto rect) {
        return makeString("[x: "_s, rect.origin.x, " y: "_s, rect.origin.y, " width: "_s, rect.size.width, " height: "_s, rect.size.height, ']');
    };

    auto pointToString = [] (auto point) {
        return makeString("[x: "_s, point.x, " y: "_s, point.y, ']');
    };

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    NSNumber *interactionRegionLayerType = [layer valueForKey:@"WKInteractionRegionType"];
    if (interactionRegionLayerType) {
        traverse = false;

        ts.dumpProperty("type"_s, interactionRegionLayerType);

        if (layer.mask) {
            TextStream::GroupScope scope(ts);
            ts << "mask"_s;
            ts.dumpProperty("frame"_s, rectToString(layer.mask.frame));
        }
    }
#endif

    ts.dumpProperty("layer bounds"_s, rectToString(layer.bounds));

    if (layer.position.x || layer.position.y)
        ts.dumpProperty("layer position"_s, pointToString(layer.position));

    if (layer.zPosition)
        ts.dumpProperty("layer zPosition"_s, makeString(layer.zPosition));

    if (layer.anchorPoint.x != 0.5 || layer.anchorPoint.y != 0.5)
        ts.dumpProperty("layer anchorPoint"_s, pointToString(layer.anchorPoint));

    if (layer.anchorPointZ)
        ts.dumpProperty("layer anchorPointZ"_s, makeString(layer.anchorPointZ));

#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
    if (layer.separated)
        ts.dumpProperty("separated"_s, true);
#endif

    if (layer.opacity != 1.0)
        ts.dumpProperty("layer opacity"_s, makeString(layer.opacity));

    if (layer.backgroundColor)
        ts.dumpProperty("layer background color"_s, WebCore::Color::createAndPreserveColorSpace(RetainPtr { layer.backgroundColor }.get()));

    if (layer.cornerRadius != 0.0)
        ts.dumpProperty("layer cornerRadius"_s, makeString(layer.cornerRadius));

    constexpr CACornerMask allCorners = kCALayerMinXMinYCorner | kCALayerMaxXMinYCorner | kCALayerMinXMaxYCorner | kCALayerMaxXMaxYCorner;
    if (layer.maskedCorners != allCorners)
        ts.dumpProperty("layer masked corners"_s, makeString(layer.maskedCorners));

    if (options & _WKCALayerTreeAsTextOptionsIncludeLayerIdentifiers) {
        if (auto layerID = WebKit::RemoteLayerTreeNode::layerID(layer))
            ts.dumpProperty("layer identifier"_s, makeString(layerID->object().toUInt64(), '-', layerID->processIdentifier().toUInt64()));
    }

    if (options & _WKCALayerTreeAsTextOptionsIncludeLayerClasses)
        ts.dumpProperty("layer class"_s, String(NSStringFromClass(layer.class)));

    if ((options & _WKCALayerTreeAsTextOptionsIncludeNames) && layer.name.length)
        ts.dumpProperty("layer name"_s, String(layer.name));

    if (options & _WKCALayerTreeAsTextOptionsIncludeTransforms) {
        if (!CATransform3DIsIdentity(layer.transform))
            ts.dumpProperty("layer transform"_s, transformToString(layer.transform));
        if (!CATransform3DIsIdentity(layer.sublayerTransform))
            ts.dumpProperty("layer sublayer transform"_s, transformToString(layer.sublayerTransform));
    }

    if (options & _WKCALayerTreeAsTextOptionsIncludeVisibility) {
        if (layer.hidden)
            ts.dumpProperty("layer hidden"_s, true);
        if (layer.masksToBounds)
            ts.dumpProperty("layer masks to bounds"_s, true);
        if (layer.geometryFlipped)
            ts.dumpProperty("layer geometry flipped"_s, true);
        if (!layer.doubleSided)
            ts.dumpProperty("layer double sided"_s, false);
    }

    if (options & _WKCALayerTreeAsTextOptionsIncludeContents) {
        if (RetainPtr<id> contents = layer.contents) {
            ts.dumpProperty("layer contents"_s, contentsDescription(contents.get()));
            if (!CGRectEqualToRect(layer.contentsRect, CGRectMake(0, 0, 1, 1)))
                ts.dumpProperty("layer contents rect"_s, rectToString(layer.contentsRect));
            if (layer.contentsScale != 1)
                ts.dumpProperty("layer contents scale"_s, makeString(layer.contentsScale));
        }
        if (auto contextID = hostedContextID(layer, options))
            ts.dumpProperty("layer hosted context"_s, *contextID);
    }

    if (options & _WKCALayerTreeAsTextOptionsIncludeAnimations) {
        RetainPtr keys = [layer.animationKeys sortedArrayUsingSelector:@selector(compare:)];
        // FIXME: Remove the suppression once https://github.com/llvm/llvm-project/pull/230818 is deployed (rdar://189710680).
        for (SUPPRESS_UNRETAINED_LOCAL NSString *key in keys.get()) {
            TextStream::GroupScope scope(ts);
            ts << "animation "_s << String(key);
            RetainPtr animation = [layer animationForKey:key];
            dumpCAAnimation(ts, animation.get());
        }
    }

    if (options & _WKCALayerTreeAsTextOptionsIncludePresentationModifiers) {
#if PLATFORM(MAC)
        RetainPtr presentationModifiers = [layer presentationModifiers];
        // FIXME: Remove the suppression once https://github.com/llvm/llvm-project/pull/230818 is deployed (rdar://189710680).
        for (SUPPRESS_UNRETAINED_LOCAL CAPresentationModifier *presentationModifier in presentationModifiers.get())
            ts.dumpProperty("presentation modifier"_s, makeString(String([presentationModifier keyPath]), ' ', identityDescription(presentationModifier)));
#endif
    }

    if (!traverse)
        return;

    dumpSublayers(ts, layer, options);
}

- (void)_addEventAttributionWithSourceID:(uint8_t)sourceID destinationURL:(NSURL *)destination sourceDescription:(NSString *)sourceDescription purchaser:(NSString *)purchaser reportEndpoint:(NSURL *)reportEndpoint optionalNonce:(NSString *)nonce applicationBundleID:(NSString *)bundleID ephemeral:(BOOL)ephemeral
{
    WebCore::PrivateClickMeasurement measurement(
        WebCore::PrivateClickMeasurement::SourceID(sourceID),
        WebCore::PCM::SourceSite(reportEndpoint),
        WebCore::PCM::AttributionDestinationSite(destination),
        bundleID,
        WallTime::now(),
        ephemeral ? WebCore::PCM::AttributionEphemeral::Yes : WebCore::PCM::AttributionEphemeral::No
    );
    if (nonce)
        measurement.setEphemeralSourceNonce({ nonce });

    _page->setPrivateClickMeasurement(WTF::move(measurement));
}

- (void)_setPageScale:(CGFloat)scale withOrigin:(CGPoint)origin
{
    _page->scalePage(scale, WebCore::roundedIntPoint(origin), [] { });
}

- (CGFloat)_pageScale
{
    return _page->pageScaleFactor();
}

- (CGFloat)_minMagnification
{
    return _page->minPageZoomFactor();
}

- (CGFloat)_maxMagnification
{
    return _page->maxPageZoomFactor();
}

- (void)_setContinuousSpellCheckingEnabledForTesting:(BOOL)enabled
{
#if PLATFORM(IOS_FAMILY)
    [_contentView setContinuousSpellCheckingEnabled:enabled];
#else
    _impl->setContinuousSpellCheckingEnabled(enabled);
#endif
}

- (void)_setGrammarCheckingEnabledForTesting:(BOOL)enabled
{
#if PLATFORM(IOS_FAMILY)
    [_contentView setGrammarCheckingEnabled:enabled];
#else
    _impl->setGrammarCheckingEnabled(enabled);
#endif
}

- (void)_setUseDarkAppearanceForTesting:(BOOL)useDarkAppearance
{
    _page->setUseDarkAppearanceForTesting(useDarkAppearance);
}

- (void)_setAppHighlightsVisibleForTesting:(BOOL)visible
{
#if ENABLE(APP_HIGHLIGHTS)
    _page->setAppHighlightsVisibility(visible ? WebCore::HighlightVisibility::Visible : WebCore::HighlightVisibility::Hidden);
#else
    UNUSED_PARAM(visible);
#endif
}

- (NSDictionary *)_contentsOfUserInterfaceItem:(NSString *)userInterfaceItem
{
    if ([userInterfaceItem isEqualToString:@"validationBubble"]) {
        RefPtr validationBubble = _page->validationBubble();
        String message = validationBubble ? validationBubble->message() : emptyString();
        double fontSize = validationBubble ? validationBubble->fontSize() : 0;
        auto anchorRect = validationBubble ? validationBubble->anchorRect() : WebCore::IntRect();
        return @{ userInterfaceItem: @{
            @"message": message.createNSString().get(),
            @"fontSize": @(fontSize),
            @"anchorRect": @{
                @"x": @(anchorRect.x()),
                @"y": @(anchorRect.y()),
                @"width": @(anchorRect.width()),
                @"height": @(anchorRect.height())
            }
        } };
    }

    if (RetainPtr contents = _page->contentsOfUserInterfaceItem(userInterfaceItem))
        return contents.autorelease();

#if PLATFORM(IOS_FAMILY)
    return [_contentView _contentsOfUserInterfaceItem:userInterfaceItem];
#else
    return nil;
#endif
}

- (void)_requestActiveNowPlayingSessionInfo:(void(^)(BOOL, BOOL, NSString*, double, double, NSInteger, NSUInteger))callback
{
    if (!_page) {
        callback(NO, NO, @"", std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN(), 0, 0);
        return;
    }

    _page->requestActiveNowPlayingSessionInfo([handler = makeBlockPtr(callback)] (bool registeredAsNowPlayingApplication, WebCore::NowPlayingInfo&& nowPlayingInfo) {
        handler(nowPlayingInfo.allowsNowPlayingControlsVisibility, registeredAsNowPlayingApplication, nowPlayingInfo.metadata.title.createNSString().get(), nowPlayingInfo.duration, nowPlayingInfo.currentTime, nowPlayingInfo.uniqueIdentifier ? nowPlayingInfo.uniqueIdentifier->toUInt64() : 0, nowPlayingInfo.updateTime);
    });
}

- (void)_setNowPlayingMetadataObserver:(void(^)(_WKNowPlayingMetadata *))observer
{
    RefPtr page = _page;
    if (!page)
        return;

    if (!observer) {
        page->setNowPlayingMetadataObserverForTesting(nullptr);
        return;
    }

    auto nowPlayingMetadataObserver = WebCore::NowPlayingMetadataObserver::create([observer = makeBlockPtr(observer)](auto& metadata) {
        RetainPtr nowPlayingMetadata = adoptNS([[_WKNowPlayingMetadata alloc] init]);
        [nowPlayingMetadata setTitle:metadata.title.createNSString().get()];
        [nowPlayingMetadata setArtist:metadata.artist.createNSString().get()];
        [nowPlayingMetadata setAlbum:metadata.album.createNSString().get()];
        [nowPlayingMetadata setSourceApplicationIdentifier:metadata.sourceApplicationIdentifier.createNSString().get()];
        observer(nowPlayingMetadata.get());
    });

    page->setNowPlayingMetadataObserverForTesting(WTF::move(nowPlayingMetadataObserver));
}

- (BOOL)_scrollingUpdatesDisabledForTesting
{
    // For subclasses to override;
    return NO;
}

- (NSString *)_scrollingTreeAsText
{
    RefPtr coordinator = _page->scrollingCoordinatorProxy();
    if (!coordinator)
        return @"";

    return coordinator->scrollingTreeAsText().createNSString().autorelease();
}

- (NSString *)_scrollingTreeIncludingNodeIDsAsText
{
    RefPtr coordinator = _page->scrollingCoordinatorProxy();
    if (!coordinator)
        return @"";

    return coordinator->scrollingTreeIncludingNodeIDsAsText().createNSString().autorelease();
}

- (double)_rubberbandHyperbolicCoefficientForTesting
{
    if (RefPtr coordinator = _page->scrollingCoordinatorProxy())
        return coordinator->rubberbandHyperbolicCoefficientForTesting();

    return 0;
}

- (void)_findOverlayStatisticsForTesting:(void (^)(NSDictionary<NSString *, NSNumber *> *))completionHandler
{
    if (RefPtr drawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>(_page->drawingArea())) {
        drawingArea->findOverlayStatisticsForTesting([completionHandler = makeBlockPtr(completionHandler)](auto&& statistics) {
            completionHandler(@{
                @"tileLayers": @(statistics.tileLayers),
                @"paintedTiles": @(statistics.paintedTiles),
                @"dimmingLayers": @(statistics.dimmingLayers),
                @"backingBytes": @(statistics.backingBytes),
                @"paintCount": @(statistics.paintCount),
                @"mappingPasses": @(statistics.mappingPasses),
                @"skippedUpdates": @(statistics.skippedUpdates),
                @"layerQueriesUnderLock": @(statistics.layerQueriesUnderLock),
                @"contentsScale": @(statistics.contentsScale),
                @"heldPaintCount": @(statistics.heldPaintCount),
                @"visibleTilesWerePaintedAtFadeIn": @(statistics.visibleTilesWerePaintedAtFadeIn),
                @"textIndicatorLayers": @(statistics.textIndicatorLayers),
                @"textIndicatorPaintCount": @(statistics.textIndicatorPaintCount),
                @"receivedTextIndicatorCount": @(statistics.receivedTextIndicatorCount),
                @"textIndicatorWasPaintedAtFadeIn": @(statistics.textIndicatorWasPaintedAtFadeIn),
            });
        });
        return;
    }
    completionHandler(@{ });
}

- (void)_setFindOverlayHoldsTilePaintsForTesting:(BOOL)holdsTilePaints
{
    if (RefPtr drawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>(_page->drawingArea()))
        drawingArea->setFindOverlayHoldsTilePaintsForTesting(holdsTilePaints);
}

- (NSArray<NSValue *> *)_findOverlayHoleRectsForTesting
{
    if (RefPtr drawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>(_page->drawingArea()))
        return createNSArray(drawingArea->findOverlayHoleRectsForTesting()).autorelease();
    return @[ ];
}

- (CGRect)_findOverlayTextIndicatorRectForTesting
{
    if (RefPtr drawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>(_page->drawingArea())) {
        if (auto rect = drawingArea->findOverlayTextIndicatorRectForTesting())
            return *rect;
    }
    return CGRectNull;
}

- (NSDictionary<NSNumber *, NSDictionary<NSString *, id> *> *)_findMatchRectsByFrameForTesting
{
    RetainPtr result { adoptNS([[NSMutableDictionary alloc] init]) };
    for (RefPtr frame = _page->mainFrame(); frame; frame = frame->traverseNext().frame) {
        auto& findOverlayData { frame->findOverlayData() };
        if (!findOverlayData)
            continue;

        RetainPtr rects { createNSArray(findOverlayData->matchRects) };
        [result setObject:@{
            @"rects": rects.get(),
            @"layerID": @(findOverlayData->rootContentsLayerID.object().toUInt64()),
            @"generation": @(frame->findOverlayDataGeneration().toUInt64()),
        } forKey:@(frame->frameID().toUInt64())];
    }
    return result.autorelease();
}

- (NSDictionary<NSNumber *, NSNumber *> *)_receivedFindOverlayDataCountsByFrameForTesting
{
    RetainPtr result { adoptNS([[NSMutableDictionary alloc] init]) };
    for (RefPtr frame = _page->mainFrame(); frame; frame = frame->traverseNext().frame)
        [result setObject:@(frame->receivedFindOverlayDataCountForTesting()) forKey:@(frame->frameID().toUInt64())];
    return result.autorelease();
}

- (pid_t)_networkProcessIdentifier
{
    RefPtr networkProcess = _page->websiteDataStore().networkProcessIfExists();
    return networkProcess ? networkProcess->processID() : 0;
}

- (uint64_t)_webPageProxyIdentifierForTesting
{
    return _page->identifier().toUInt64();
}

- (void)_setScrollingUpdatesDisabledForTesting:(BOOL)disabled
{
}

- (unsigned long)_countOfUpdatesWithLayerChanges
{
    if (RefPtr drawingAreaProxy = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>(_page->drawingArea()))
        return drawingAreaProxy->countOfTransactionsWithNonEmptyLayerChanges();

    return 0;
}

- (void)_doAfterNextPresentationUpdateWithoutWaitingForAnimatedResizeForTesting:(void (^)(void))updateBlock
{
    [self _internalDoAfterNextPresentationUpdate:updateBlock withoutWaitingForPainting:NO withoutWaitingForAnimatedResize:YES];
}

- (void)_disableBackForwardSnapshotVolatilityForTesting
{
    WebKit::ViewSnapshotStore::singleton().setDisableSnapshotVolatilityForTesting(true);
}

- (BOOL)_beginBackSwipeForTesting
{
#if PLATFORM(MAC)
    return _impl->beginBackSwipeForTesting();
#else
    if (RefPtr gestureController = _gestureController)
        return gestureController->beginSimulatedSwipeInDirectionForTesting(WebKit::ViewGestureController::SwipeDirection::Back);
    return NO;
#endif
}

- (BOOL)_completeBackSwipeForTesting
{
#if PLATFORM(MAC)
    return _impl->completeBackSwipeForTesting();
#else
    if (RefPtr gestureController = _gestureController)
        return gestureController->completeSimulatedSwipeInDirectionForTesting(WebKit::ViewGestureController::SwipeDirection::Back);
    return NO;
#endif
}

- (BOOL)_didCallEndSwipeGestureForTesting
{
#if PLATFORM(MAC)
    return _impl->didCallEndSwipeGestureForTesting();
#else
    return _gestureController && _gestureController->didCallEndSwipeGesture();
#endif
}

- (void)_resetNavigationGestureStateForTesting
{
#if PLATFORM(MAC)
    if (RefPtr gestureController = _impl->gestureController())
        gestureController->reset();
#else
    if (RefPtr gestureController = _gestureController)
        gestureController->reset();
#endif
}

- (void)_setShareSheetCompletesImmediatelyWithResolutionForTesting:(BOOL)resolved
{
    _resolutionForShareSheetImmediateCompletionForTesting = resolved;
}

- (void)_processWillSuspendForTesting:(void (^)(void))completionHandler
{
    if (!_page) {
        completionHandler();
        return;
    }
    protect(_page->legacyMainFrameProcess())->sendPrepareToSuspend(WebKit::IsSuspensionImminent::No, 0.0, [completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler();
    });
}

- (void)_processWillSuspendImminentlyForTesting
{
    if (_page)
        protect(_page->legacyMainFrameProcess())->sendPrepareToSuspend(WebKit::IsSuspensionImminent::Yes, 0.0, [] { });
}

- (void)_processDidResumeForTesting
{
    if (_page)
        protect(_page->legacyMainFrameProcess())->sendProcessDidResume(WebKit::AuxiliaryProcessProxy::ResumeReason::ForegroundActivity);
}

- (void)_setThrottleStateForTesting:(int)value
{
    if (!_page)
        return;

    protect(_page->legacyMainFrameProcess())->setThrottleStateForTesting(static_cast<WebKit::ProcessThrottleState>(value));
}

- (NSString *)_processAssertionTypeForTesting
{
    if (!_page)
        return nil;

    auto assertionType = protect(_page->legacyMainFrameProcess())->throttler().assertionTypeForTesting();
    if (!assertionType)
        return nil;

    return WebKit::processAssertionTypeDescription(*assertionType).createNSString().autorelease();
}

- (NSString *)_processAssertionTypeForTestingInProcess:(pid_t)processIdentifier
{
    if (!_page)
        return nil;

    std::optional<WebKit::ProcessAssertionType> assertionType;
    _page->forEachWebContentProcess([&](auto& process, auto) {
        if (process.processID() == processIdentifier)
            assertionType = process.throttler().assertionTypeForTesting();
    });
    if (!assertionType)
        return nil;

    return WebKit::processAssertionTypeDescription(*assertionType).createNSString().autorelease();
}

- (BOOL)_hasDropNearSuspendedAssertionTimerForTesting
{
    return _page && protect(protect(_page->legacyMainFrameProcess())->throttler())->isDropNearSuspendedAssertionTimerActiveForTesting();
}

- (void)_forceWebProcessToTaskSuspendForTesting:(pid_t)processIdentifier
{
    if (!_page)
        return;

    _page->forEachWebContentProcess([&](auto& process, auto) {
        if (process.processID() == processIdentifier)
            protect(process.throttler())->invalidateAllActivitiesAndDropAssertion();
    });
}

- (void)_setJetsamBoostEnabledForTesting:(BOOL)enabled
{
#if PLATFORM(MAC) && USE(RUNNINGBOARD)
    if (_page)
        protect(_page->legacyMainFrameProcess())->setJetsamBoostEnabled(enabled);
#else
    UNUSED_PARAM(enabled);
#endif
}

- (BOOL)_hasServiceWorkerBackgroundActivityForTesting
{
    return _page && protect(_page->configuration().processPool())->hasServiceWorkerBackgroundActivityForTesting();
}

- (BOOL)_hasServiceWorkerForegroundActivityForTesting
{
    return _page && protect(_page->configuration().processPool())->hasServiceWorkerForegroundActivityForTesting();
}

- (void)_denyNextUserMediaRequest
{
#if ENABLE(MEDIA_STREAM)
    WebKit::UserMediaProcessManager::singleton().denyNextUserMediaRequest();
#endif
}

- (void)_setIndexOfGetDisplayMediaDeviceSelectedForTesting:(NSNumber *)nsIndex
{
#if ENABLE(MEDIA_STREAM)
    if (!_page)
        return;

    std::optional<unsigned> index;
    if (nsIndex)
        index = nsIndex.unsignedIntValue;

    if (RefPtr pageForTesting = _page->pageForTesting())
        pageForTesting->setIndexOfGetDisplayMediaDeviceSelectedForTesting(index);
#endif
}

- (void)_setMediaCapturePermissionPromptHandlerForTesting:(void (^)(_WKMediaCapturePermissionPromptForTesting *))handler runsPreview:(BOOL)runsPreview
{
#if ENABLE(MEDIA_STREAM)
    if (!_page)
        return;

    if (!handler) {
        _page->setMediaPermissionPromptHandlerForTesting(nullptr, false);
        return;
    }

    _page->setMediaPermissionPromptHandlerForTesting([handler = makeBlockPtr(handler)](Ref<WebKit::MediaPermissionPromptForTesting>&& prompt) {
        handler(adoptNS([[_WKMediaCapturePermissionPromptForTesting alloc] _initWithPrompt:WTF::move(prompt)]).get());
    }, runsPreview);
#else
    UNUSED_PARAM(handler);
    UNUSED_PARAM(runsPreview);
#endif
}

#if PLATFORM(MAC)
- (_WKTabCapturePickerForTesting *)_showTabCapturePickerForTesting:(void (^)(WKWebView *))completionHandler
{
    if (!_page) {
        completionHandler(nil);
        return nil;
    }

    Ref picker = WebKit::DisplayCaptureSessionManager::singleton().showTabPickerForTesting(*_page, [completionHandler = makeBlockPtr(completionHandler)](RefPtr<WebKit::WebPageProxy>&& pickedPage) {
        completionHandler(pickedPage ? pickedPage->cocoaView().get() : nil);
    });
    return adoptNS([[_WKTabCapturePickerForTesting alloc] _initWithPicker:picker]).autorelease();
}
#endif // PLATFORM(MAC)

- (void)_setSystemCanPromptForGetDisplayMediaForTesting:(BOOL)canPrompt
{
#if ENABLE(MEDIA_STREAM)
    if (!_page)
        return;

    if (RefPtr pageForTesting = _page->pageForTesting())
        pageForTesting->setSystemCanPromptForGetDisplayMediaForTesting(!!canPrompt);
#endif
}

- (void)_setTabPickedForGetDisplayMediaForTesting:(WKWebView *)capturedWebView
{
#if ENABLE(MEDIA_STREAM)
    if (!_page)
        return;

    if (RefPtr pageForTesting = _page->pageForTesting())
        pageForTesting->setTabPickedForGetDisplayMediaForTesting(capturedWebView ? capturedWebView->_page.get() : nullptr);
#else
    UNUSED_PARAM(capturedWebView);
#endif
}

- (NSValue *)_tabCaptureCursorLocationForTesting
{
#if HAVE(WINDOW_CAPTURE)
    if (!_page)
        return nil;

    if (auto location = _page->tabCaptureWindowCursorLocationForTesting())
        return [NSValue valueWithPoint:*location];
#endif
    return nil;
}

- (double)_mediaCaptureReportingDelayForTesting
{
    return _page->mediaCaptureReportingDelay().value();
}

- (void)_setMediaCaptureReportingDelayForTesting:(double)captureReportingDelay
{
    _page->setMediaCaptureReportingDelay(Seconds(captureReportingDelay));
}

- (BOOL)_wirelessVideoPlaybackDisabled
{
#if ENABLE(VIDEO_PRESENTATION_MODE)
    if (RefPtr playbackSessionManager = _page->playbackSessionManager())
        return playbackSessionManager->wirelessVideoPlaybackDisabled();
#endif
    return false;
}

- (double)_maximumSeekableTime
{
#if ENABLE(VIDEO_PRESENTATION_MODE)
    if (RefPtr playbackSessionManager = _page->playbackSessionManager()) {
        auto ranges = playbackSessionManager->seekableRanges();
        if (ranges.length())
            return ranges.maximumBufferedTime().toDouble();
    }
#endif
    return std::numeric_limits<double>::quiet_NaN();
}

- (NSUInteger)_textExtractionTextRecognitionCountForTesting
{
#if ENABLE(TEXT_EXTRACTION_FILTER)
    return _textExtractionTextRecognitionCount;
#else
    return 0;
#endif
}

- (CGRect)_lastVideoPresentationSetupRectForTesting
{
#if ENABLE(VIDEO_PRESENTATION_MODE)
    if (RefPtr videoPresentationManager = _page->videoPresentationManager())
        return videoPresentationManager->lastSetupFullscreenRectForTesting();
#endif
    return CGRectZero;
}

- (NSDictionary<NSString *, id> *)_videoProjectionStateForTesting
{
#if ENABLE(VIDEO_PRESENTATION_MODE)
    if (RefPtr videoPresentationManager = _page->videoPresentationManager())
        return videoPresentationManager->projectionStateForTesting().autorelease();
#endif
    return nil;
}

- (BOOL)_setSpatialVideoCameraForTesting:(CGFloat)yaw pitch:(CGFloat)pitch fieldOfView:(CGFloat)fieldOfView
{
#if ENABLE(VIDEO_PRESENTATION_MODE)
    if (RefPtr videoPresentationManager = _page->videoPresentationManager())
        return videoPresentationManager->setSpatialCameraForTesting(yaw, pitch, fieldOfView);
#endif
    return NO;
}

- (void)_doAfterProcessingAllPendingMouseEvents:(dispatch_block_t)action
{
    _page->doAfterProcessingAllPendingMouseEvents([action = makeBlockPtr(action)] {
        action();
    });
}

- (void)_doAfterProcessingAllPendingKeyEvents:(dispatch_block_t)action
{
    _page->doAfterProcessingAllPendingKeyEvents([action = makeBlockPtr(action)] {
        action();
    });
}

+ (void)_setApplicationBundleIdentifier:(NSString *)bundleIdentifier
{
    setApplicationBundleIdentifierOverride(StringImpl::create(bundleIdentifier).get());
}

+ (void)_clearApplicationBundleIdentifierTestingOverride
{
    clearApplicationBundleIdentifierTestingOverride();
}

- (BOOL)_hasSleepDisabler
{
    return _page && _page->hasSleepDisabler();
}

- (NSString*)_scrollbarStateForScrollingNodeID:(uint64_t)scrollingNodeID processID:(uint64_t)processID isVertical:(bool)isVertical
{
    if (!_page || !ObjectIdentifier<WebCore::ProcessIdentifierType>::isValidIdentifier(processID) || !ObjectIdentifier<WebCore::ScrollingNodeIDType>::isValidIdentifier(scrollingNodeID))
        return @"";
    return _page->scrollbarStateForScrollingNodeID(WebCore::ScrollingNodeID(ObjectIdentifier<WebCore::ScrollingNodeIDType>(scrollingNodeID), ObjectIdentifier<WebCore::ProcessIdentifierType>(processID)), isVertical).createNSString().autorelease();
}

- (WKWebViewAudioRoutingArbitrationStatus)_audioRoutingArbitrationStatus
{
#if ENABLE(ROUTING_ARBITRATION)
    WeakPtr arbitrator = _page->legacyMainFrameProcess().audioSessionRoutingArbitrator();
    if (!arbitrator)
        return WKWebViewAudioRoutingArbitrationStatusNone;

    switch (arbitrator->arbitrationStatus()) {
    case WebKit::AudioSessionRoutingArbitratorProxy::ArbitrationStatus::None: return WKWebViewAudioRoutingArbitrationStatusNone;
    case WebKit::AudioSessionRoutingArbitratorProxy::ArbitrationStatus::Pending: return WKWebViewAudioRoutingArbitrationStatusPending;
    case WebKit::AudioSessionRoutingArbitratorProxy::ArbitrationStatus::Active: return WKWebViewAudioRoutingArbitrationStatusActive;
    default: ASSERT_NOT_REACHED();
    }
#else
    return WKWebViewAudioRoutingArbitrationStatusNone;
#endif
}

- (double)_audioRoutingArbitrationUpdateTime
{
#if ENABLE(ROUTING_ARBITRATION)
    WeakPtr arbitrator = _page->legacyMainFrameProcess().audioSessionRoutingArbitrator();
    if (!arbitrator)
        return 0;

    return arbitrator->arbitrationUpdateTime().secondsSinceEpoch().seconds();
#else
    return 0;
#endif
}

- (void)_doAfterActivityStateUpdate:(void (^)(void))completionHandler
{
    _page->addActivityStateUpdateCompletionHandler(makeBlockPtr(completionHandler));
}

- (BOOL)_hasAudibleMediaActivityForTestingInProcess:(pid_t)processIdentifier
{
    if (!_page)
        return NO;

    bool hasAudibleMediaActivity = false;
    _page->forEachWebContentProcess([&](auto& process, auto) {
        if (process.processID() == processIdentifier)
            hasAudibleMediaActivity = process.hasAudibleMediaActivityForTesting();
    });
    return hasAudibleMediaActivity;
}

- (NSNumber *)_suspendMediaPlaybackCounter
{
    return @(_page->suspendMediaPlaybackCounter());
}

- (void)_setPrivateClickMeasurementOverrideTimerForTesting:(BOOL)overrideTimer completionHandler:(void(^)(void))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler();

    pageForTesting->setPrivateClickMeasurementOverrideTimer(overrideTimer, [completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler();
    });
}

- (void)_setPrivateClickMeasurementAttributionReportURLsForTesting:(NSURL *)sourceURL destinationURL:(NSURL *)destinationURL completionHandler:(void(^)(void))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler();

    pageForTesting->setPrivateClickMeasurementAttributionReportURLs(sourceURL, destinationURL, [completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler();
    });
}

- (void)_setPrivateClickMeasurementAttributionTokenPublicKeyURLForTesting:(NSURL *)url completionHandler:(void(^)(void))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler();

    pageForTesting->setPrivateClickMeasurementTokenPublicKeyURL(url, [completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler();
    });
}

- (void)_setPrivateClickMeasurementAttributionTokenSignatureURLForTesting:(NSURL *)url completionHandler:(void(^)(void))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler();

    pageForTesting->setPrivateClickMeasurementTokenSignatureURL(url, [completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler();
    });
}

- (void)_setPrivateClickMeasurementAppBundleIDForTesting:(NSString *)appBundleID completionHandler:(void(^)(void))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler();

    pageForTesting->setPrivateClickMeasurementAppBundleID(appBundleID, [completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler();
    });
}

- (void)_dumpPrivateClickMeasurement:(void(^)(NSString *))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler(nil);

    pageForTesting->dumpPrivateClickMeasurement([completionHandler = makeBlockPtr(completionHandler)](const String& privateClickMeasurement) {
        completionHandler(privateClickMeasurement.createNSString().get());
    });
}

- (BOOL)_shouldBypassGeolocationPromptForTesting
{
    // For subclasses to override.
    return NO;
}

- (void)_didShowContextMenu
{
    // For subclasses to override.
}

- (void)_didDismissContextMenu
{
    // For subclasses to override.
}

- (void)_resetInteraction
{
#if PLATFORM(IOS_FAMILY)
    [_contentView cleanUpInteraction];
    [_contentView setUpInteraction];
#endif
}

- (void)_didPresentContactPicker
{
    // For subclasses to override.
}

- (void)_didDismissContactPicker
{
    // For subclasses to override.
}

- (void)_dismissContactPickerWithContacts:(NSArray *)contacts
{
#if PLATFORM(IOS_FAMILY)
    [_contentView _dismissContactPickerWithContacts:contacts];
#endif
}

- (void)_getRenderTreeAsStringWithCompletionHandler:(void(^)(NSString *, NSError *))callback
{
    _page->getRenderTreeExternalRepresentation([callback = makeBlockPtr(callback)] (const String& result) {
        callback(result.createNSString().get(), nil);
    });
}

- (void)_getSelectionAsAttributedStringForTesting:(void (^)(NSAttributedString *))completionHandler
{
    _page->getSelectionAsAttributedStringForTesting([completionHandler = makeBlockPtr(completionHandler)](const WebCore::AttributedString& attributedString) {
        completionHandler(attributedString.nsAttributedString().get());
    });
}

- (void)_lastNavigationWasAppInitiated:(void(^)(BOOL))completionHandler
{
    _page->lastNavigationWasAppInitiated([completionHandler = makeBlockPtr(completionHandler)] (bool isAppInitiated) {
        completionHandler(isAppInitiated);
    });
}

- (void)_appPrivacyReportTestingData:(void(^)(struct WKAppPrivacyReportTestingData data))completionHandler
{
    _page->appPrivacyReportTestingData([completionHandler = makeBlockPtr(completionHandler)] (auto&& appPrivacyReportTestingData) {
        completionHandler({ appPrivacyReportTestingData.hasLoadedAppInitiatedRequestTesting, appPrivacyReportTestingData.hasLoadedNonAppInitiatedRequestTesting, appPrivacyReportTestingData.didPerformSoftUpdate });
    });
}

- (void)_clearAppPrivacyReportTestingData:(void(^)(void))completionHandler
{
    _page->clearAppPrivacyReportTestingData([completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler();
    });
}

- (void)_isLayerTreeFrozenForTesting:(void (^)(BOOL frozen))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler(false);

    pageForTesting->isLayerTreeFrozen([completionHandler = makeBlockPtr(completionHandler)](bool isFrozen) {
        completionHandler(isFrozen);
    });
}

- (void)_isLayerTreeFrozenForFrame:(_WKFrameHandle *)frameHandle completionHandler:(void (^)(BOOL frozen))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    auto frameID = frameHandle->_frameHandle->frameID();
    if (!pageForTesting || !frameID)
        return completionHandler(NO);

    pageForTesting->isLayerTreeFrozen(*frameID, [completionHandler = makeBlockPtr(completionHandler)](bool isFrozen) {
        completionHandler(isFrozen);
    });
}

- (void)_numberOfLiveDocumentsForTesting:(void (^)(NSUInteger count))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler(0);

    pageForTesting->numberOfLiveDocuments([completionHandler = makeBlockPtr(completionHandler)](uint64_t count) {
        completionHandler(static_cast<NSUInteger>(count));
    });
}

- (void)_enabledJSCTiersForTesting:(void (^)(NSArray<NSString *> *tiers))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler(@[]);

    pageForTesting->enabledJSCTiers([completionHandler = makeBlockPtr(completionHandler)](Vector<String>&& tiers) {
        completionHandler(createNSArray(tiers).get());
    });
}

- (void)_setDisplayForTesting:(uint32_t)displayID nominalFramesPerSecond:(unsigned)nominalFramesPerSecond
{
    if (RefPtr pageForTesting = _page->pageForTesting())
        pageForTesting->setDisplayForTesting(displayID, nominalFramesPerSecond);
}

#if PLATFORM(MAC)
- (void)_simulateDisplayRefreshRateChangeForTesting:(unsigned)nominalFramesPerSecond
{
    if (auto displayID = _page->displayID())
        protect(_page->configuration().processPool())->setDisplayNominalFramesPerSecondForTesting(*displayID, nominalFramesPerSecond ? std::optional { nominalFramesPerSecond } : std::nullopt);
}
#endif

- (void)_preferredRenderingUpdateIntervalsForTesting:(void (^)(NSArray<NSNumber *> *))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler(@[ ]);

    pageForTesting->preferredRenderingUpdateIntervalsInMilliseconds([completionHandler = makeBlockPtr(completionHandler)](Vector<double>&& intervals) {
        completionHandler(createNSArray(intervals, [](double interval) {
            return @(interval);
        }).get());
    });
}

- (void)_computePagesForPrinting:(_WKFrameHandle *)handle completionHandler:(void(^)(void))completionHandler
{
    // A default-constructed PrintInfo has a zero-sized page, which makes the printing layout
    // divide by zero, so pretend we're printing to US Letter paper.
    WebKit::PrintInfo printInfo;
    printInfo.pageSetupScaleFactor = 1;
    printInfo.availablePaperWidth = 612;
    printInfo.availablePaperHeight = 792;
    _page->computePagesForPrinting(*handle->_frameHandle->frameID(), printInfo, [completionHandler = makeBlockPtr(completionHandler)] (const Vector<WebCore::IntRect>&, double, const WebCore::FloatBoxExtent&) {
        completionHandler();
    });
}

- (NSData *)_drawPagesToPDFSynchronouslyForTesting:(_WKFrameHandle *)handle pageCount:(NSUInteger)pageCount
{
    RefPtr frame = WebKit::WebFrameProxy::webFrame(*handle->_frameHandle->frameID());
    if (!frame)
        return nil;

    WebKit::PrintInfo printInfo;
    printInfo.pageSetupScaleFactor = 1;
    printInfo.availablePaperWidth = 612;
    printInfo.availablePaperHeight = 792;
    // Outlives this call if the wait gives up.
    auto result = Box<RetainPtr<NSData>>::create();
    auto replyID = _page->drawPagesToPDF(*frame, printInfo, 0, pageCount, [result](API::Data* data) {
        if (data)
            *result = toNSData(data->span());
    });
    if (replyID)
        WebKit::PendingSnapshotDrawing::wait(*replyID);
    return result->autorelease();
}

- (void)_printProcessIdentifierForTesting:(void(^)(pid_t))completionHandler
{
    auto lockdownMode = protect(_page->legacyMainFrameProcess())->lockdownMode();
    protect(_page->configuration().processPool())->whenPrintProcessReady(lockdownMode, [completionHandler = makeBlockPtr(completionHandler)](WebKit::WebProcessProxy* process) {
        completionHandler(process ? process->processID() : 0);
    });
}

- (void)_setPrintProcessIdleTimeoutForTesting:(NSTimeInterval)timeout
{
    protect(_page->configuration().processPool())->setPrintProcessIdleTimeoutForTesting(Seconds { timeout });
}

- (void)_setAlwaysUsePrintProcessForRemoteSnapshottingForTesting:(BOOL)alwaysUse
{
    _page->setAlwaysUsePrintProcessForRemoteSnapshottingForTesting(alwaysUse);
}

- (void)_printProcessDrawingCountsForTesting:(void(^)(NSUInteger, NSUInteger))completionHandler
{
    Ref gpuProcess = WebKit::GPUProcessProxy::getOrCreate();
    gpuProcess->printProcessDrawingCountsForTesting([completionHandler = makeBlockPtr(completionHandler)](uint64_t drawnInPrintProcess, uint64_t drawnAfterPrintProcessFailed) {
        completionHandler(drawnInPrintProcess, drawnAfterPrintProcessFailed);
    });
}

- (NSString *)_printProcessAssertionTypeForTesting
{
    auto lockdownMode = protect(_page->legacyMainFrameProcess())->lockdownMode();
    auto identifier = protect(_page->configuration().processPool())->readyPrintProcessIdentifier(lockdownMode);
    if (!identifier)
        return nil;

    RefPtr process = WebKit::WebProcessProxy::processForIdentifier(*identifier);
    if (!process)
        return nil;

    auto assertionType = process->throttler().assertionTypeForTesting();
    if (!assertionType)
        return nil;

    return WebKit::processAssertionTypeDescription(*assertionType).createNSString().autorelease();
}

- (void)_endPrintingForTesting:(void(^)(void))completionHandler
{
    _page->endPrinting([completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler();
    });
}

- (void)_gpuToWebProcessConnectionCountForTesting:(void(^)(NSUInteger))completionHandler
{
    RefPtr gpuProcess = _page->configuration().processPool().gpuProcess();
    if (!gpuProcess) {
        completionHandler(0);
        return;
    }

    gpuProcess->webProcessConnectionCountForTesting([completionHandler = makeBlockPtr(completionHandler)](uint64_t count) {
        completionHandler(count);
    });
}

- (void)_runDisplayListDataTestsInGPUProcessWithWebFonts:(NSArray<NSData *> *)webFonts completionHandler:(void(^)(NSArray<NSString *> *))completionHandler
{
#if ENABLE(GPU_PROCESS)
    Ref gpuProcess = WebKit::GPUProcessProxy::getOrCreate();
    auto fonts = makeVector(webFonts, [](NSData *data) -> std::optional<Ref<WebCore::SharedBuffer>> {
        return WebCore::SharedBuffer::create(data);
    });
    gpuProcess->runDisplayListDataTestsForTesting(WTF::move(fonts), [completionHandler = makeBlockPtr(completionHandler)](std::optional<Vector<String>>&& failures) {
        if (!failures) {
            completionHandler(@[ @"The GPU process did not finish the tests" ]);
            return;
        }
        completionHandler(createNSArray(*failures).get());
    });
#else
    completionHandler(@[ @"The GPU process is not enabled" ]);
#endif
}

- (void)_setConnectedToHardwareConsoleForTesting:(BOOL)connected
{
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    WebKit::WindowServerConnection::singleton().hardwareConsoleStateChanged(connected ? WebKit::WindowServerConnection::HardwareConsoleState::Connected : WebKit::WindowServerConnection::HardwareConsoleState::Disconnected);
#endif
}

- (void)_setSystemPreviewCompletionHandlerForLoadTesting:(void(^)(bool))completionHandler
{
#if USE(SYSTEM_PREVIEW)
    _page->setSystemPreviewCompletionHandlerForLoadTesting(makeBlockPtr(completionHandler));
#endif
}

- (void)_createMediaSessionCoordinatorForTesting:(id <_WKMediaSessionCoordinator>)privateCoordinator completionHandler:(void(^)(BOOL))completionHandler
{
#if ENABLE(MEDIA_SESSION_COORDINATOR)
    class WKMediaSessionCoordinatorForTesting
        : public WebKit::MediaSessionCoordinatorProxyPrivate
        , public WebCore::MediaSessionCoordinatorClient {
        WTF_MAKE_TZONE_ALLOCATED_INLINE(WKMediaSessionCoordinatorForTesting);
    public:

        static Ref<WKMediaSessionCoordinatorForTesting> create(id <_WKMediaSessionCoordinator> privateCoordinator)
        {
            return adoptRef(*new WKMediaSessionCoordinatorForTesting(privateCoordinator));
        }

        USING_CAN_MAKE_WEAKPTR(WebCore::MediaSessionCoordinatorClient);

        void ref() const final { WebKit::MediaSessionCoordinatorProxyPrivate::ref(); }
        void deref() const final { WebKit::MediaSessionCoordinatorProxyPrivate::deref(); }

    private:
        explicit WKMediaSessionCoordinatorForTesting(id <_WKMediaSessionCoordinator> clientCoordinator)
            : WebKit::MediaSessionCoordinatorProxyPrivate()
            , m_clientCoordinator(clientCoordinator)
        {
            lazyInitialize(m_coordinatorDelegate, adoptNS([[WKMediaSessionCoordinatorHelper alloc] initWithCoordinator:this]));
            [m_clientCoordinator setDelegate:m_coordinatorDelegate.get()];
        }

        void seekSessionToTime(double time, CompletionHandler<void(bool)>&& callback) final
        {
            if (RefPtr coordinatorClient = client())
                coordinatorClient->seekSessionToTime(time, WTF::move(callback));
            else
                callback(false);
        }

        void playSession(std::optional<double> atTime, std::optional<MonotonicTime> hostTime, CompletionHandler<void(bool)>&& callback) final
        {
            if (RefPtr coordinatorClient = client())
                coordinatorClient->playSession(WTF::move(atTime), WTF::move(hostTime), WTF::move(callback));
            else
                callback(false);
        }

        void pauseSession(CompletionHandler<void(bool)>&& callback) final
        {
            if (RefPtr coordinatorClient = client())
                coordinatorClient->pauseSession(WTF::move(callback));
            else
                callback(false);
        }

        void setSessionTrack(const String& trackIdentifier, CompletionHandler<void(bool)>&& callback) final
        {
            if (RefPtr coordinatorClient = client())
                coordinatorClient->setSessionTrack(trackIdentifier, WTF::move(callback));
            else
                callback(false);
        }

        void coordinatorStateChanged(WebCore::MediaSessionCoordinatorState state) final
        {
            if (RefPtr coordinatorClient = client())
                coordinatorClient->coordinatorStateChanged(state);
        }

        NODELETE std::optional<WebCore::ExceptionData> result(bool success) const
        {
            if (!success)
                return { WebCore::ExceptionData { WebCore::ExceptionCode::InvalidStateError, String() } };

            return { };
        }

        String identifier() const
        {
            return [m_clientCoordinator identifier];
        }

        void join(WebKit::MediaSessionCommandCompletionHandler&& callback) final
        {
            [m_clientCoordinator joinWithCompletion:makeBlockPtr([weakThis = WeakPtr { *this }, callback = WTF::move(callback)] (BOOL success) mutable {
                if (!weakThis) {
                    callback(WebCore::ExceptionData { WebCore::ExceptionCode::InvalidStateError, String() });
                    return;
                }

                callback(weakThis->result(success));
            }).get()];
        }

        void leave() final
        {
            [m_clientCoordinator leave];
        }

        void seekTo(double time, WebKit::MediaSessionCommandCompletionHandler&& callback) final
        {
            [m_clientCoordinator seekTo:time withCompletion:makeBlockPtr([weakThis = WeakPtr { *this }, callback = WTF::move(callback)] (BOOL success) mutable {
                if (!weakThis) {
                    callback(WebCore::ExceptionData { WebCore::ExceptionCode::InvalidStateError, String() });
                    return;
                }

                callback(weakThis->result(success));
            }).get()];
        }

        void play(WebKit::MediaSessionCommandCompletionHandler&& callback) final
        {
            [m_clientCoordinator playWithCompletion:makeBlockPtr([weakThis = WeakPtr { *this }, callback = WTF::move(callback)] (BOOL success) mutable {
                if (!weakThis) {
                    callback(WebCore::ExceptionData { WebCore::ExceptionCode::InvalidStateError, String() });
                    return;
                }

                callback(weakThis->result(success));
            }).get()];
        }

        void pause(WebKit::MediaSessionCommandCompletionHandler&& callback) final
        {
            [m_clientCoordinator pauseWithCompletion:makeBlockPtr([weakThis = WeakPtr { *this }, callback = WTF::move(callback)] (BOOL success) mutable {
                if (!weakThis) {
                    callback(WebCore::ExceptionData { WebCore::ExceptionCode::InvalidStateError, String() });
                    return;
                }

                callback(weakThis->result(success));
            }).get()];
        }

        void setTrack(const String& track, WebKit::MediaSessionCommandCompletionHandler&& callback) final
        {
            [m_clientCoordinator setTrack:track.createNSString().get() withCompletion:makeBlockPtr([weakThis = WeakPtr { *this }, callback = WTF::move(callback)] (BOOL success) mutable {
                if (!weakThis) {
                    callback(WebCore::ExceptionData { WebCore::ExceptionCode::InvalidStateError, String() });
                    return;
                }

                callback(weakThis->result(success));
            }).get()];
        }

        void positionStateChanged(const std::optional<WebCore::MediaPositionState>& state) final
        {
            if (!state) {
                [m_clientCoordinator positionStateChanged:nil];
                return;
            }

            _WKMediaPositionState position = {
                .duration = state->duration,
                .playbackRate = state->playbackRate,
                .position = state->position
            };
            [m_clientCoordinator positionStateChanged:&position];
        }

        void readyStateChanged(WebCore::MediaSessionReadyState state) final
        {
            static_assert(static_cast<size_t>(WebCore::MediaSessionReadyState::Havenothing) == static_cast<size_t>(WKMediaSessionReadyStateHaveNothing), "WKMediaSessionReadyStateHaveNothing does not match WebKit value");
            static_assert(static_cast<size_t>(WebCore::MediaSessionReadyState::Havemetadata) == static_cast<size_t>(WKMediaSessionReadyStateHaveMetadata), "WKMediaSessionReadyStateHaveMetadata does not match WebKit value");
            static_assert(static_cast<size_t>(WebCore::MediaSessionReadyState::Havecurrentdata) == static_cast<size_t>(WKMediaSessionReadyStateHaveCurrentData), "WKMediaSessionReadyStateHaveCurrentData does not match WebKit value");
            static_assert(static_cast<size_t>(WebCore::MediaSessionReadyState::Havefuturedata) == static_cast<size_t>(WKMediaSessionReadyStateHaveFutureData), "WKMediaSessionReadyStateHaveFutureData does not match WebKit value");
            static_assert(static_cast<size_t>(WebCore::MediaSessionReadyState::Haveenoughdata) == static_cast<size_t>(WKMediaSessionReadyStateHaveEnoughData), "WKMediaSessionReadyStateHaveEnoughData does not match WebKit value");

            [m_clientCoordinator readyStateChanged:static_cast<_WKMediaSessionReadyState>(state)];
        }

        void playbackStateChanged(WebCore::MediaSessionPlaybackState state) final
        {
            static_assert(static_cast<size_t>(WebCore::MediaSessionPlaybackState::None) == static_cast<size_t>(WKMediaSessionPlaybackStateNone), "WKMediaSessionPlaybackStateNone does not match WebKit value");
            static_assert(static_cast<size_t>(WebCore::MediaSessionPlaybackState::Paused) == static_cast<size_t>(WKMediaSessionPlaybackStatePaused), "WKMediaSessionPlaybackStatePaused does not match WebKit value");
            static_assert(static_cast<size_t>(WebCore::MediaSessionPlaybackState::Playing) == static_cast<size_t>(WKMediaSessionPlaybackStatePlaying), "WKMediaSessionPlaybackStatePlaying does not match WebKit value");

            [m_clientCoordinator playbackStateChanged:static_cast<_WKMediaSessionPlaybackState>(state)];
        }

        void trackIdentifierChanged(const String& identifier) final
        {
            [m_clientCoordinator trackIdentifierChanged:identifier.createNSString().get()];
        }

    private:
        const RetainPtr<id<_WKMediaSessionCoordinator>> m_clientCoordinator;
        const RetainPtr<WKMediaSessionCoordinatorHelper> m_coordinatorDelegate;
    };

    ASSERT(!_impl->mediaSessionCoordinatorForTesting());

    _impl->setMediaSessionCoordinatorForTesting(WKMediaSessionCoordinatorForTesting::create(privateCoordinator).ptr());
    _impl->page().createMediaSessionCoordinator(*_impl->mediaSessionCoordinatorForTesting(), [completionHandler = makeBlockPtr(completionHandler)] (bool success) {
        completionHandler(success);
    });
#else

    completionHandler(NO);

#endif
}

- (BOOL)_isLoggerEnabledForTesting
{
    return _page->logger().enabled();
}

- (void)_terminateIdleServiceWorkersForTesting
{
    Ref protectedProcessProxy = _page->legacyMainFrameProcess();
    RefPtr store = protectedProcessProxy->websiteDataStore();
    RefPtr networkProcess = store ? store->networkProcessIfExists() : nullptr;
    if (networkProcess)
        networkProcess->terminateIdleServiceWorkers(protectedProcessProxy->coreProcessIdentifier(), [] { });
}

- (void)_flushScriptSourceProfilerForTesting:(void(^)(void))completionHandler
{
#if ENABLE(SCRIPT_SOURCE_PROFILING) && ENABLE(IPC_TESTING_API)
    Ref aggregator = CallbackAggregator::create(makeBlockPtr(completionHandler));
    if (!_page)
        return;
    _page->forEachWebContentProcess([&](auto& process, auto) {
        process.flushScriptSourceProfilerForTesting([aggregator] { });
    });
#else
    completionHandler();
#endif
}

- (void)_getNotifyStateForTesting:(NSString *)notificationName completionHandler:(void(^)(NSNumber *))completionHandler
{
#if ENABLE(NOTIFY_BLOCKING)
    protect(_page->legacyMainFrameProcess())->getNotifyStateForTesting(notificationName, [completionHandler = WTF::move(completionHandler)](std::optional<uint64_t> result) mutable {
        if (!result) {
            completionHandler(nil);
            return;
        }
        completionHandler(@(result.value()));
    });
#else
    completionHandler(nil);
#endif
}

+ (NSUInteger)_suspendedRemotePageNetworkActivityCountForTesting
{
    return WebKit::SuspendedPageProxy::remotePagesWithNetworkActivityCountForTesting();
}

- (BOOL)_hasAccessibilityActivityForTesting
{
#if ENABLE(WEB_PROCESS_SUSPENSION_DELAY)
    return _page->hasAccessibilityActivityForTesting();
#else
    return NO;
#endif
}

+ (BOOL)_isAccessibilityEnabledForTesting
{
    return !WebCore::isAccessibilityModeOff(WebKit::WebProcessProxy::accessibilityModeForWebContent());
}

+ (void)_resetAccessibilityModeForTesting
{
    WebKit::WebProcessProxy::resetAccessibilityModeForTesting();
}

- (void)_setMediaVolumeForTesting:(float)mediaVolume
{
    _page->setMediaVolume(mediaVolume);
}

- (NSDictionary<NSString *, id> *)_propertiesOfLayerWithID:(unsigned long long)layerID
{
    if (!layerID)
        return nil;
    RetainPtr layer = downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(protect(_page->drawingArea()))->layerWithIDForTesting({ ObjectIdentifier<WebCore::PlatformLayerIdentifierType>(layerID), _page->legacyMainFrameProcess().coreProcessIdentifier() });
    if (!layer)
        return nil;

    return @{
        @"bounds" : @{
            @"x" : @(layer.get().bounds.origin.x),
            @"y" : @(layer.get().bounds.origin.y),
            @"width" : @(layer.get().bounds.size.width),
            @"height" : @(layer.get().bounds.size.height),

        },
        @"position" : @{
            @"x" : @(layer.get().position.x),
            @"y" : @(layer.get().position.y),
        },
        @"zPosition" : @(layer.get().zPosition),
        @"anchorPoint" : @{
            @"x" : @(layer.get().anchorPoint.x),
            @"y" : @(layer.get().anchorPoint.y),
        },
        @"anchorPointZ" : @(layer.get().anchorPointZ),
        @"transform" : @{
            @"m11" : @(layer.get().transform.m11),
            @"m12" : @(layer.get().transform.m12),
            @"m13" : @(layer.get().transform.m13),
            @"m14" : @(layer.get().transform.m14),

            @"m21" : @(layer.get().transform.m21),
            @"m22" : @(layer.get().transform.m22),
            @"m23" : @(layer.get().transform.m23),
            @"m24" : @(layer.get().transform.m24),

            @"m31" : @(layer.get().transform.m31),
            @"m32" : @(layer.get().transform.m32),
            @"m33" : @(layer.get().transform.m33),
            @"m34" : @(layer.get().transform.m34),

            @"m41" : @(layer.get().transform.m41),
            @"m42" : @(layer.get().transform.m42),
            @"m43" : @(layer.get().transform.m43),
            @"m44" : @(layer.get().transform.m44),
        },
        @"sublayerTransform" : @{
            @"m11" : @(layer.get().sublayerTransform.m11),
            @"m12" : @(layer.get().sublayerTransform.m12),
            @"m13" : @(layer.get().sublayerTransform.m13),
            @"m14" : @(layer.get().sublayerTransform.m14),

            @"m21" : @(layer.get().sublayerTransform.m21),
            @"m22" : @(layer.get().sublayerTransform.m22),
            @"m23" : @(layer.get().sublayerTransform.m23),
            @"m24" : @(layer.get().sublayerTransform.m24),

            @"m31" : @(layer.get().sublayerTransform.m31),
            @"m32" : @(layer.get().sublayerTransform.m32),
            @"m33" : @(layer.get().sublayerTransform.m33),
            @"m34" : @(layer.get().sublayerTransform.m34),

            @"m41" : @(layer.get().sublayerTransform.m41),
            @"m42" : @(layer.get().sublayerTransform.m42),
            @"m43" : @(layer.get().sublayerTransform.m43),
            @"m44" : @(layer.get().sublayerTransform.m44),
        },

        @"hidden" : @(layer.get().hidden),
        @"doubleSided" : @(layer.get().doubleSided),
        @"masksToBounds" : @(layer.get().masksToBounds),
        @"contentsScale" : @(layer.get().contentsScale),
        @"rasterizationScale" : @(layer.get().rasterizationScale),
        @"opaque" : @(layer.get().opaque),
        @"opacity" : @(layer.get().opacity),
    };
}

- (NSString *)_delegatedZoomOverrideAsTextForTesting
{
#if PLATFORM(MAC)
    if (RefPtr drawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxyMac>(protect(_page->drawingArea())))
        return drawingArea->delegatedZoomOverrideAsTextForTesting().createNSString().autorelease();
    return @"";
#else
    // Magnification gestures, and so the override, are macOS only. Empty is also what having no override looks
    // like, so a caller on another platform wouldn't be able to tell the difference.
    ASSERT_NOT_REACHED();
    return @"";
#endif
}

- (void)_textFragmentRangesWithCompletionHandlerForTesting:(void(^)(NSArray<NSValue *> *fragmentRanges))completionHandler
{
    _page->getTextFragmentRanges([completion = makeBlockPtr(completionHandler)](const Vector<WebKit::EditingRange> editingRanges) {
        RetainPtr<NSMutableArray<NSValue *>> resultRanges = [NSMutableArray array];
        for (auto editingRange : editingRanges) {
            NSRange resultRange = editingRange;
            if (resultRange.location != NSNotFound)
                [resultRanges addObject:[NSValue valueWithRange:resultRange]];
        }
        completion(resultRanges.get());
    });
}

- (CGRect)_textIndicatorBoundingRectForTesting
{
    RefPtr textIndicator = _page->textIndicator();
    if (!textIndicator)
        return CGRectNull;

    return textIndicator->textBoundingRectInRootViewCoordinates();
}

- (void)_setTextIndicatorFadeSuspendedForTesting:(BOOL)suspended
{
    _page->setIsTextIndicatorFadeSuspendedForTesting(suspended);
}

#if ENABLE(HORIZONTAL_BANNER_VIEW_OVERLAYS)
- (void)_enableColorExtensionBehaviorForHorizontalBannerViewOverlaysForTesting
{
    _adjustedColorExtensionsForBannerViewOverlaysEnablement = WebKit::AdjustedColorExtensionsForBannerViewOverlaysEnablement::ForcedOnForTesting;
}

- (void)_disableColorExtensionBehaviorForHorizontalBannerViewOverlaysForTesting
{
    _adjustedColorExtensionsForBannerViewOverlaysEnablement = WebKit::AdjustedColorExtensionsForBannerViewOverlaysEnablement::ForcedOffForTesting;
}

- (void)_clearColorExtensionBehaviorOverridesForHorizontalBannerViewOverlaysForTesting
{
    _adjustedColorExtensionsForBannerViewOverlaysEnablement = WebKit::AdjustedColorExtensionsForBannerViewOverlaysEnablement::EnabledIfHorizontalBannerViewPresent;
}
#endif

- (void)_cancelFixedColorExtensionFadeAnimationsForTesting
{
#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)
    for (auto side : WebCore::allBoxSides)
        [_fixedColorExtensionViews.at(side) cancelFadeAnimation];
#endif
#if ENABLE(HORIZONTAL_BANNER_VIEW_OVERLAYS)
    [_systemBackgroundColorExtensionViews.left() cancelFadeAnimation];
    [_systemBackgroundColorExtensionViews.right() cancelFadeAnimation];
#endif
}

- (void)_startMonitoringWheelEventsForTestingWithCompletionHandler:(void(^)(void))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler();

    pageForTesting->startMonitoringWheelEventsForTesting([completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler();
    });
}

- (void)_waitForWheelEventsToCompleteForTestingWithCompletionHandler:(void(^)(void))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler();

    pageForTesting->waitForWheelEventsToCompleteForTesting(false, [completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler();
    });
}

- (void)_waitForWheelEventsAndMomentumToCompleteForTestingWithCompletionHandler:(void(^)(void))completionHandler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return completionHandler();

    pageForTesting->waitForWheelEventsToCompleteForTesting(true, [completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler();
    });
}

- (unsigned)_forwardedLogsCountForTesting
{
#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
    return WebKit::LogStream::logCountForTesting();
#else
    return 0;
#endif
}

- (bool)_receivedLogsDuringLaunchForTesting
{
#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
    if (RefPtr mainFrame = _page->mainFrame())
        return mainFrame->process().receivedLogsDuringLaunchForTesting();
#endif
    return 0;
}

- (void)_modelProcessModelPlayerCountForTesting:(void(^)(NSUInteger))completionHandler
{
#if ENABLE(MODEL_PROCESS)
    RefPtr modelProcess = _page->configuration().processPool().modelProcess();
    if (!modelProcess) {
        completionHandler(0);
        return;
    }

    modelProcess->modelPlayerCountForTesting([completionHandler = makeBlockPtr(completionHandler)](uint64_t count) {
        completionHandler(count);
    });
#else
    completionHandler(0);
#endif
}

- (NSString *)_webContentProcessVariantForFrame:(_WKFrameHandle *)frameHandle
{
    if (!_page)
        return @"standard";

    RefPtr<WebKit::WebProcessProxy> process;

    if (frameHandle) {
        auto frameID = frameHandle->_frameHandle.get() ? frameHandle->_frameHandle->frameID() : std::nullopt;
        if (!frameID)
            return @"standard";

        process = _page->processContainingFrame(frameID);
        if (!process)
            process = _page->legacyMainFrameProcess();
    } else {
        // No frameHandle provided, check main frame process
        process = _page->legacyMainFrameProcess();
    }

    if (!process || !process->hasConnection())
        return @"standard";

    Ref connection = process->connection();

    // The connection's peer pid is unavailable for ExtensionKit processes.
    if (auto pid = process->processID()) {
        char path[PROC_PIDPATHINFO_MAXSIZE] = "\0";
        int length = proc_pidpath(pid, path, sizeof(path));
        if (length > 0) {
            RetainPtr<NSString> processPath = [NSString stringWithUTF8String:path];
            if ([[processPath lastPathComponent] hasPrefix:@"com.apple.WebKit.WebContent.EnhancedSecurity"])
                return @"security";

            if ([[processPath lastPathComponent] hasPrefix:@"com.apple.WebKit.WebContent.CaptivePortal"])
                return @"lockdown";

            if ([[processPath lastPathComponent] hasPrefix:@"com.apple.WebKit.WebContent"])
                return @"standard";
        }
    }

#if USE(APPLE_INTERNAL_SDK)

#if !PLATFORM(IOS_FAMILY)
    bool hasAllowJIT = hasEntitlement(connection->xpcConnection(), "com.apple.security.cs.allow-jit"_s);
    bool hasVerifiedJIT = hasEntitlement(connection->xpcConnection(), "com.apple.private.verified-jit"_s);
    bool hasSingleJIT = hasEntitlement(connection->xpcConnection(), "com.apple.security.cs.single-jit"_s);
    bool hasJIT = hasAllowJIT || hasVerifiedJIT || hasSingleJIT;

    bool hasEnhancedSecurityEntitlement = hasEntitlement(connection->xpcConnection(), "com.apple.private.webkit.enhanced-security"_s);

    bool hasEnhancedSecurity = hasEnhancedSecurityEntitlement || !hasJIT;
    bool hasLockdownMode = !hasAllowJIT && !hasEnhancedSecurity;

#else
    bool hasEnhancedSecurity = hasEntitlement(connection->xpcConnection(), "com.apple.private.webkit.enhanced-security"_s);
    bool hasLockdownMode = hasEntitlement(connection->xpcConnection(), "com.apple.private.webkit.lockdown-mode"_s);

#endif

    if (hasLockdownMode)
        return @"lockdown";
    if (hasEnhancedSecurity)
        return @"security";

#endif
    return @"standard";
}

#if ENABLE(THREADED_ANIMATIONS)
- (NSString *)_animationStackForLayerWithIDInMainFrame:(unsigned long long)layerID
{
    return [self _animationStackForLayerWithID:layerID processID:_page->legacyMainFrameProcess().coreProcessIdentifier().toUInt64()];
}

- (NSString *)_animationStackForLayerWithID:(unsigned long long)layerID processID:(uint64_t)processID
{
    auto animationStackJSON = [&] -> String {
        if (!ObjectIdentifier<WebCore::PlatformLayerIdentifierType>::isValidIdentifier(layerID)
            || !ObjectIdentifier<WebCore::ProcessIdentifierType>::isValidIdentifier(processID))
            return emptyString();

        WebCore::PlatformLayerIdentifier platformLayerID {
            ObjectIdentifier<WebCore::PlatformLayerIdentifierType>(layerID),
            ObjectIdentifier<WebCore::ProcessIdentifierType>(processID)
        };
        if (RefPtr drawingAreaProxy = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>(_page->drawingArea())) {
            if (RefPtr nodeStack = drawingAreaProxy->animationStackForNodeWithIDForTesting(platformLayerID))
                return nodeStack->toJSONForTesting()->toJSONString();
        }
        if (RefPtr scrollingCoordinator = _page->scrollingCoordinatorProxy())
            return scrollingCoordinator->animationStackJSONForNodeWithIDForTesting(platformLayerID);
        return emptyString();
    }();
    return animationStackJSON.createNSString().autorelease();
}

- (NSString *)_progressBasedTimelinesForScrollingNodeID:(uint64_t)scrollingNodeID processID:(uint64_t)processID
{
    auto timelines = [&] -> HashSet<Ref<WebKit::RemoteProgressBasedTimeline>> {
        if (!ObjectIdentifier<WebCore::ProcessIdentifierType>::isValidIdentifier(processID)
            || !ObjectIdentifier<WebCore::ScrollingNodeIDType>::isValidIdentifier(scrollingNodeID))
            return { };

        RefPtr scrollingCoordinator = _page->scrollingCoordinatorProxy();
        if (!scrollingCoordinator)
            return { };

        return scrollingCoordinator->timelinesForScrollingNodeIDForTesting({
            ObjectIdentifier<WebCore::ScrollingNodeIDType>(scrollingNodeID),
            ObjectIdentifier<WebCore::ProcessIdentifierType>(processID)
        });
    }();

    Ref convertedTimelines = JSON::Array::create();
    for (auto& timeline : timelines)
        convertedTimelines->pushObject(timeline->toJSONForTesting());

    Ref object = JSON::Object::create();
    object->setArray("timelines"_s, WTF::move(convertedTimelines));
    return object->toJSONString().createNSString().autorelease();
}

- (NSString *)_monotonicTimelinesForProcessID:(uint64_t)processID
{
    auto timelines = [&] -> HashSet<Ref<WebKit::RemoteMonotonicTimeline>> {
        if (!ObjectIdentifier<WebCore::ProcessIdentifierType>::isValidIdentifier(processID))
            return { };

        RefPtr scrollingCoordinator = _page->scrollingCoordinatorProxy();
        if (!scrollingCoordinator)
            return { };

        return scrollingCoordinator->monotonicTimelinesForProcessForTesting(ObjectIdentifier<WebCore::ProcessIdentifierType>(processID));
    }();

    Ref convertedTimelines = JSON::Array::create();
    for (auto& timeline : timelines)
        convertedTimelines->pushObject(timeline->toJSONForTesting());

    Ref object = JSON::Object::create();
    object->setArray("timelines"_s, WTF::move(convertedTimelines));
    return object->toJSONString().createNSString().autorelease();
}

- (bool)_schedulesUpdatesForMonotonicAnimations
{
    return downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(protect(_page->drawingArea()))->schedulesUpdatesForMonotonicAnimationsForTesting();
}
#endif

- (bool)_displayLinkWantsHighFrameRate
{
    return downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(protect(_page->drawingArea()))->displayLinkWantsHighFrameRateForTesting();
}

- (void)_lastPageLoadNetworkActivityCompletionCodeForTesting:(void(^)(NSNumber * _Nullable))completionHandler
{
    auto completionHandlerCopy = makeBlockPtr(completionHandler);
    protect(protect(_page->websiteDataStore())->networkProcess())->lastPageLoadNetworkActivityCompletionCodeForTesting(_page->sessionID(), _page->webPageIDInMainFrameProcess(), [completionHandlerCopy = WTF::move(completionHandlerCopy)](std::optional<WebKit::NetworkActivityTracker::CompletionCode> code) {
        completionHandlerCopy(code ? @(static_cast<uint8_t>(*code)) : nil);
    });
}

- (void)_setNavigationResponseProcessSwapReplyHandlerForTesting:(void (^)(_WKNavigationResponseProcessSwapDecision, void (^)(void)))handler
{
    RefPtr pageForTesting = _page->pageForTesting();
    if (!pageForTesting)
        return;

    if (!handler) {
        pageForTesting->setNavigationResponseProcessSwapReplyHandler(nullptr);
        return;
    }

    pageForTesting->setNavigationResponseProcessSwapReplyHandler([handler = makeBlockPtr(handler)](const WebKit::NavigationResponseProcessSwapResult& result, CompletionHandler<void()>&& sendReply) {
        // Keeps the block alive if it clears the handler.
        auto protectedHandler = handler;
        auto decision = WTF::switchOn(result,
            [](WebCore::ProcessIdentifier) {
                return _WKNavigationResponseProcessSwapDecisionSwap;
            }, [](WebKit::NavigationResponseWithoutProcessSwap withoutProcessSwap) {
                return withoutProcessSwap == WebKit::NavigationResponseWithoutProcessSwap::ResumeLoad ? _WKNavigationResponseProcessSwapDecisionResumeLoad : _WKNavigationResponseProcessSwapDecisionCancelLoad;
            }
        );
        protectedHandler(decision, makeBlockPtr([sendReply = WTF::move(sendReply)] mutable {
            if (sendReply)
                sendReply();
        }).get());
    });
}

- (void)_topDocumentURLsInBackForwardCacheAtIndexForTesting:(NSInteger)relativeIndex completionHandler:(void(^)(NSArray<NSURL *> *))completionHandler
{
    _page->getBackForwardCacheEntryTopDocumentURLsForTesting(static_cast<int>(relativeIndex), [completionHandler = makeBlockPtr(completionHandler)] (Vector<URL>&& topDocumentURLs) {
        completionHandler(createNSArray(topDocumentURLs, [] (auto& url) {
            return url.createNSURL();
        }).get());
    });
}

- (STWebpageController *)_screenTimeWebpageController
{
#if ENABLE(SCREEN_TIME)
    return _screenTimeWebpageController.get();
#else
    return nil;
#endif
}

- (_WKPlatformVisualEffectView *)_screenTimeBlurredSnapshot
{
#if ENABLE(SCREEN_TIME)
    return _screenTimeBlurredSnapshot.get();
#else
    return nil;
#endif
}

#if PLATFORM(IOS_FAMILY)
+ (void)_setVisibilityEndowmentForTesting:(BOOL)isVisible
{
#if ENABLE(ENDOWMENT_BASED_APPLICATION_STATE_TRACKING)
    WebKit::EndowmentStateTracker::singleton().setStateForTesting(isVisible, isVisible);
#endif
}
#endif

- (void)_setSiteIsolationPageLoadTelemetryDelayForTesting:(NSTimeInterval)delay
{
    _page->setSiteIsolationPageLoadTelemetryDelayForTesting(Seconds { delay });
}

- (BOOL)_isSiteIsolationPageLoadTelemetryScheduledForTesting
{
    return _page->isSiteIsolationPageLoadTelemetryScheduledForTesting();
}

@end

#if ENABLE(MEDIA_SESSION_COORDINATOR)
@implementation WKMediaSessionCoordinatorHelper {
    WeakPtr<WebCore::MediaSessionCoordinatorClient> m_coordinatorClient;
}

- (id)initWithCoordinator:(WebCore::MediaSessionCoordinatorClient*)coordinator
{
    self = [super init];
    if (!self)
        return nil;
    m_coordinatorClient = coordinator;
    return self;
}

- (void)seekSessionToTime:(double)time withCompletion:(void(^)(BOOL))completionHandler
{
    protect(*m_coordinatorClient)->seekSessionToTime(time, makeBlockPtr(completionHandler));
}

- (void)playSessionWithCompletion:(void(^)(BOOL))completionHandler
{
    protect(*m_coordinatorClient)->playSession({ }, std::optional<MonotonicTime>(), makeBlockPtr(completionHandler));
}

- (void)pauseSessionWithCompletion:(void(^)(BOOL))completionHandler
{
    protect(*m_coordinatorClient)->pauseSession(makeBlockPtr(completionHandler));
}

- (void)setSessionTrack:(NSString*)trackIdentifier withCompletion:(void(^)(BOOL))completionHandler
{
    protect(*m_coordinatorClient)->setSessionTrack(trackIdentifier, makeBlockPtr(completionHandler));
}

- (void)coordinatorStateChanged:(_WKMediaSessionCoordinatorState)state
{
    static_assert(static_cast<size_t>(WebCore::MediaSessionCoordinatorState::Waiting) == static_cast<size_t>(WKMediaSessionCoordinatorStateWaiting), "WKMediaSessionCoordinatorStateWaiting does not match WebKit value");
    static_assert(static_cast<size_t>(WebCore::MediaSessionCoordinatorState::Joined) == static_cast<size_t>(WKMediaSessionCoordinatorStateJoined), "WKMediaSessionCoordinatorStateJoined does not match WebKit value");
    static_assert(static_cast<size_t>(WebCore::MediaSessionCoordinatorState::Closed) == static_cast<size_t>(WKMediaSessionCoordinatorStateClosed), "WKMediaSessionCoordinatorStateClosed does not match WebKit value");

    protect(*m_coordinatorClient)->coordinatorStateChanged(static_cast<WebCore::MediaSessionCoordinatorState>(state));
}

@end
#endif

@implementation _WKNowPlayingMetadata : NSObject
- (void)dealloc
{
IGNORE_NULL_CHECK_WARNINGS_BEGIN
    self.title = nil;
    self.artist = nil;
    self.album = nil;
    self.sourceApplicationIdentifier = nil;
IGNORE_NULL_CHECK_WARNINGS_END

    [super dealloc];
}
@end
