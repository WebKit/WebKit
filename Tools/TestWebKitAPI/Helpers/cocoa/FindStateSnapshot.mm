/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#import "Helpers/cocoa/FindStateSnapshot.h"

#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <QuartzCore/QuartzCore.h>
#import <WebKit/WKFrameInfo.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKWebViewConfiguration.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFrameHandle.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <wtf/BlockPtr.h>
#import <wtf/Box.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

namespace TestWebKitAPI {

static void captureFrameFindStates(TestWKWebView *webView, _WKFrameTreeNode *node, Vector<unsigned>& path, Vector<FrameFindState>& frames)
{
    NSDictionary *state = [webView objectByEvaluatingJavaScript:@"({ selectedText: getSelection().toString(), scrollX, scrollY, hasFocus: document.hasFocus() })" inFrame:node.info];
    frames.append({
        .path = path,
        .selectedText = state[@"selectedText"],
        .scrollPosition = CGPointMake([state[@"scrollX"] doubleValue], [state[@"scrollY"] doubleValue]),
        .hasFocus = static_cast<bool>([state[@"hasFocus"] boolValue]),
    });

    unsigned index = 0;
    for (_WKFrameTreeNode *child in node.childFrames) {
        path.append(index++);
        captureFrameFindStates(webView, child, path, frames);
        path.removeLast();
    }
}

static void findTextIndicatorRect(CALayer *layer, CALayer *rootLayer, Class indicatorClass, CGRect& result)
{
    if ([layer isKindOfClass:indicatorClass])
        result = [layer convertRect:layer.bounds toLayer:rootLayer];
    for (CALayer *sublayer in layer.sublayers)
        findTextIndicatorRect(sublayer, rootLayer, indicatorClass, result);
}

void countMouseEvents(TestWKWebView *webView, WKFrameInfo *frame)
{
    [webView objectByEvaluatingJavaScript:@"window.mouseDownEventCount = 0;"
        "window.contextMenuEventCount = 0;"
        "addEventListener('mousedown', () => ++window.mouseDownEventCount);"
        "addEventListener('contextmenu', event => {"
        "    ++window.contextMenuEventCount;"
        "    event.preventDefault();"
        "});"
        "true" inFrame:frame];
}

int mouseDownEventCount(TestWKWebView *webView, WKFrameInfo *frame)
{
    return [[webView objectByEvaluatingJavaScript:@"window.mouseDownEventCount" inFrame:frame] intValue];
}

int contextMenuEventCount(TestWKWebView *webView, WKFrameInfo *frame)
{
    return [[webView objectByEvaluatingJavaScript:@"window.contextMenuEventCount" inFrame:frame] intValue];
}

unsigned textMatchMarkerCountInFrame(TestWKWebView *webView, WKFrameInfo *frame)
{
    return [[webView objectByEvaluatingJavaScript:@"(() => {"
        "    let count = 0;"
        "    const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);"
        "    while (walker.nextNode())"
        "        count += internals.markerCountForNode(walker.currentNode, 'textmatch');"
        "    return count;"
        "})()" inFrame:frame] unsignedIntValue];
}

CGRect installedTextIndicatorRect(TestWKWebView *webView)
{
    CGRect result = CGRectNull;
    findTextIndicatorRect(webView.layer, webView.layer, NSClassFromString(@"WebTextIndicatorLayer"), result);
    return result;
}

RetainPtr<WKWebViewConfiguration> configurationWithInternals()
{
    return [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
}

void setFindOverlayInUIProcessEnabled(WKWebViewConfiguration *configuration, bool enabled)
{
    EXPECT_TRUE(hasFeature(@"FindOverlayInUIProcessEnabled"));
    EXPECT_TRUE(hasFeature(@"AlwaysUseFindOverlayInUIProcess"));
    setFeatureEnabled(configuration, @"FindOverlayInUIProcessEnabled", enabled);
    setFeatureEnabled(configuration, @"AlwaysUseFindOverlayInUIProcess", enabled);
}

RetainPtr<WKWebViewConfiguration> configurationWithFindOverlayInUIProcess(RetainPtr<WKWebViewConfiguration> configuration)
{
    if (!configuration)
        configuration = adoptNS([WKWebViewConfiguration new]);
    setFindOverlayInUIProcessEnabled(configuration, true);
    return configuration;
}

uint64_t frameIdentifier(WKFrameInfo *frame)
{
    return [frame _handle].frameID;
}

NSDictionary<NSString *, id> *findMatchRectsEntry(TestWKWebView *webView, uint64_t frameID)
{
    return [webView _findMatchRectsByFrameForTesting][@(frameID)];
}

Vector<CGRect> findMatchRectsInPayloadOrder(TestWKWebView *webView, uint64_t frameID)
{
    Vector<CGRect> rects;
    for (NSValue *rect in findMatchRectsEntry(webView, frameID)[@"rects"]) {
#if PLATFORM(MAC)
        rects.append(rect.rectValue);
#else
        rects.append(rect.CGRectValue);
#endif
    }
    return rects;
}

Vector<CGRect> findMatchRects(TestWKWebView *webView, uint64_t frameID)
{
    auto rects { findMatchRectsInPayloadOrder(webView, frameID) };
    std::ranges::sort(rects, [](const CGRect& a, const CGRect& b) {
        return std::pair { CGRectGetMinY(a), CGRectGetMinX(a) } < std::pair { CGRectGetMinY(b), CGRectGetMinX(b) };
    });
    return rects;
}

CGRect firstFindMatchRect(TestWKWebView *webView, uint64_t frameID)
{
    auto rects { findMatchRects(webView, frameID) };
    return rects.isEmpty() ? CGRectNull : rects.first();
}

uint64_t findMatchRectsGeneration(TestWKWebView *webView, uint64_t frameID)
{
    return [findMatchRectsEntry(webView, frameID)[@"generation"] unsignedLongLongValue];
}

unsigned receivedFindOverlayDataCount(TestWKWebView *webView, uint64_t frameID)
{
    return [[webView _receivedFindOverlayDataCountsByFrameForTesting][@(frameID)] unsignedIntValue];
}

unsigned long long findMatchRectsLayerID(TestWKWebView *webView, uint64_t frameID)
{
    return [findMatchRectsEntry(webView, frameID)[@"layerID"] unsignedLongLongValue];
}

bool waitForFindMatchRectCount(TestWKWebView *webView, uint64_t frameID, size_t count)
{
    return Util::waitFor([&] {
        return findMatchRects(webView, frameID).size() == count;
    });
}

bool rectsAreNearlyEqual(CGRect a, CGRect b)
{
    auto nearlyEqual { [](CGFloat x, CGFloat y) {
        return std::abs(x - y) <= 1;
    } };
    return nearlyEqual(CGRectGetMinX(a), CGRectGetMinX(b)) && nearlyEqual(CGRectGetMinY(a), CGRectGetMinY(b)) && nearlyEqual(CGRectGetWidth(a), CGRectGetWidth(b)) && nearlyEqual(CGRectGetHeight(a), CGRectGetHeight(b));
}

bool waitForRectsInEachRootFrame(TestWKWebView *webView)
{
    RetainPtr mainFrame { [webView mainFrame].info };
    RetainPtr childFrame { [webView mainFrame].childFrames.firstObject.info };
    uint64_t mainFrameID { frameIdentifier(mainFrame) };
    if ([childFrame _processIdentifier] != [mainFrame _processIdentifier])
        return waitForFindMatchRectCount(webView, mainFrameID, 1) && waitForFindMatchRectCount(webView, frameIdentifier(childFrame), 1);
    return waitForFindMatchRectCount(webView, mainFrameID, 2);
}

NSArray<NSArray<NSNumber *> *> *visibleMatchCenters(TestWKWebView *webView, WKFrameInfo *frame, NSString *elementID, NSString *query)
{
    RetainPtr queryAsJSONArray { adoptNS([[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:@[ query ] options:0 error:nil] encoding:NSUTF8StringEncoding]) };
    return [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"(() => {"
        "    const [query] = %@;"
        "    const walker = document.createTreeWalker(document.getElementById('%@'), NodeFilter.SHOW_TEXT);"
        "    const root = document.documentElement;"
        "    const centers = [];"
        "    for (let text = walker.nextNode(); text; text = walker.nextNode()) {"
        "        for (let offset = text.data.indexOf(query); offset >= 0; offset = text.data.indexOf(query, offset + query.length)) {"
        "            const range = document.createRange();"
        "            range.setStart(text, offset);"
        "            range.setEnd(text, offset + query.length);"
        "            for (const rect of range.getClientRects()) {"
        "                const x = rect.left + rect.width / 2;"
        "                const y = rect.top + rect.height / 2;"
        "                if (x >= 0 && x < root.clientWidth && y >= 0 && y < root.clientHeight)"
        "                    centers.push([x + scrollX, y + scrollY]);"
        "            }"
        "        }"
        "    }"
        "    return centers;"
        "})()", queryAsJSONArray.get(), elementID] inFrame:frame];
}

size_t visibleMatchCountWithoutRect(NSArray<NSArray<NSNumber *> *> *centers, const Vector<CGRect>& rects)
{
    size_t count { 0 };
    for (NSArray<NSNumber *> *center in centers) {
        CGPoint point { CGPointMake(center[0].doubleValue, center[1].doubleValue) };
        if (!std::ranges::any_of(rects, [&](const CGRect& rect) { return CGRectContainsPoint(rect, point); }))
            ++count;
    }
    return count;
}

int channelValueBlendedWithFindOverlayColor(int channelValue)
{
    constexpr int findOverlayChannelValue { 26 };
    constexpr int findOverlayAlpha { 64 };
    return static_cast<int>(std::lround((channelValue * (255 - findOverlayAlpha) + findOverlayChannelValue * findOverlayAlpha) / 255.));
}

bool waitUntil(MonotonicTime deadline, NOESCAPE const Function<bool()>& predicate)
{
    do {
        if (predicate())
            return true;
        Util::runFor(0.1_s);
    } while (MonotonicTime::now() < deadline);
    return false;
}

void killProcessAndWaitForExit(pid_t processIdentifier)
{
    kill(processIdentifier, SIGKILL);
    while (!kill(processIdentifier, 0))
        Util::spinRunLoop();
}

// Debug builds prefix the GraphicsLayer name with a description of the layer.
static bool isContentRootLayer(CALayer *layer)
{
    return [layer.name hasSuffix:@"content root"];
}

static bool hasContentRootAncestor(CALayer *layer)
{
    for (CALayer *ancestor = layer.superlayer; ancestor; ancestor = ancestor.superlayer) {
        if (isContentRootLayer(ancestor))
            return true;
    }
    return false;
}

static size_t contentsByteCount(id contents)
{
    if (!contents)
        return 0;
    auto typeID { CFGetTypeID(static_cast<CFTypeRef>(contents)) };
    if (typeID == CGImageGetTypeID()) {
        auto image { static_cast<CGImageRef>(contents) };
        return CGImageGetBytesPerRow(image) * CGImageGetHeight(image);
    }
#if !PLATFORM(WATCHOS)
    if (typeID == IOSurfaceGetTypeID())
        return IOSurfaceGetAllocSize(static_cast<IOSurfaceRef>(contents));
#endif
    return 0;
}

std::array<float, 4> timingFunctionControlPoints(CAMediaTimingFunction *timingFunction)
{
    std::array<float, 2> firstControlPoint { };
    std::array<float, 2> secondControlPoint { };
    [timingFunction getControlPointAtIndex:1 values:firstControlPoint.data()];
    [timingFunction getControlPointAtIndex:2 values:secondControlPoint.data()];
    return { firstControlPoint[0], firstControlPoint[1], secondControlPoint[0], secondControlPoint[1] };
}

void pauseFindOverlayFade(CALayer *layer)
{
    CFTimeInterval time { [layer convertTime:CACurrentMediaTime() fromLayer:nil] };
    layer.speed = 0;
    layer.timeOffset = time;
}

void resumeFindOverlayFade(CALayer *layer)
{
    CFTimeInterval pausedTime { layer.timeOffset };
    layer.speed = 1;
    layer.timeOffset = 0;
    layer.beginTime = 0;
    layer.beginTime = [layer convertTime:CACurrentMediaTime() fromLayer:nil] - pausedTime;
}

static std::optional<FindOverlayLayerState::OpacityAnimation> opacityAnimation(CALayer *layer)
{
    for (NSString *key in layer.animationKeys) {
        RetainPtr basicAnimation { dynamic_objc_cast<CABasicAnimation>([layer animationForKey:key]) };
        if (![[basicAnimation keyPath] isEqualToString:@"opacity"])
            continue;

        return FindOverlayLayerState::OpacityAnimation {
            .toValue = [[basicAnimation toValue] floatValue],
            .duration = [basicAnimation duration],
            .timingFunctionControlPoints = timingFunctionControlPoints([basicAnimation timingFunction]),
            .timeSinceBegin = [layer convertTime:CACurrentMediaTime() fromLayer:nil] - [basicAnimation beginTime],
        };
    }
    return std::nullopt;
}

// The overlay's TileControllers name their tiles by their position. The text indicator's tiles are not find overlay tiles.
bool isFindOverlayTileLayer(CALayer *layer)
{
    if (![layer.name hasPrefix:@"tile at "])
        return false;
    for (CALayer *ancestor = layer.superlayer; ancestor; ancestor = ancestor.superlayer) {
        if ([ancestor.name hasSuffix:@"Find overlay text indicator"])
            return false;
    }
    return true;
}

static bool isPaintedTile(CALayer *layer)
{
    if (!isFindOverlayTileLayer(layer))
        return false;
    RetainPtr<id> contents { layer.contents };
#if PLATFORM(WATCHOS)
    return !!contents;
#else
    if (!contents || CFGetTypeID(static_cast<CFTypeRef>(contents)) != IOSurfaceGetTypeID())
        return false;
    auto surface { static_cast<IOSurfaceRef>(contents.get()) };
    return IOSurfaceGetWidth(surface) > 1 || IOSurfaceGetHeight(surface) > 1;
#endif
}

// A TileController scales its tiles to the page scale, so measure the contents scale in the container's space.
static CGFloat contentsScaleInContainer(CALayer *tile, CALayer *containerLayer)
{
    CGFloat unitWidth { [containerLayer convertRect:CGRectMake(0, 0, 1, 1) fromLayer:tile].size.width };
    if (unitWidth <= 0)
        return tile.contentsScale;
    return std::round(tile.contentsScale / unitWidth * 4096) / 4096;
}

static void addPaintedTiles(CALayer *layer, CALayer *containerLayer, FindOverlayLayerState& state)
{
    for (CALayer *sublayer in layer.sublayers) {
        if (!isPaintedTile(sublayer)) {
            addPaintedTiles(sublayer, containerLayer, state);
            continue;
        }
        state.tileContentsScales.append(contentsScaleInContainer(sublayer, containerLayer));
        state.tileContentsByteCount += contentsByteCount(sublayer.contents);
    }
}

#if PLATFORM(IOS_FAMILY)
static void addAnimationKeys(CALayer *layer, Vector<String>& keys)
{
    for (NSString *key in layer.animationKeys)
        keys.append(key);
    for (CALayer *sublayer in layer.sublayers)
        addAnimationKeys(sublayer, keys);
}

static void addContainerViewState(TestWKWebView *webView, CALayer *layer, FindOverlayLayerState& state)
{
#if HAVE(UIFINDINTERACTION)
    RetainPtr layerForFindOverlay { webView._layerForFindOverlay };
#else
    UNUSED_PARAM(webView);
    RetainPtr<CALayer> layerForFindOverlay;
#endif
    for (CALayer *ancestor = layer.superlayer; ancestor; ancestor = ancestor.superlayer) {
        if (ancestor == layerForFindOverlay)
            state.isInLayerForFindOverlay = true;
    }
    addAnimationKeys(layer, state.animationKeys);
    for (CALayer *sublayer in layer.sublayers) {
        if ([sublayer.name hasSuffix:@"Find overlay text indicator clip"])
            ++state.textIndicatorLayerCount;
    }
    state.textIndicatorIsLastSublayer = [layer.sublayers.lastObject.name hasSuffix:@"Find overlay text indicator clip"];

    RetainPtr view { dynamic_objc_cast<UIView>(layer.superlayer.delegate) };
    if (!view)
        return;
    RetainPtr viewOfLayerForFindOverlay { [view superview] };
    state.containerViewIsLastSubviewOfLayerForFindOverlay = layerForFindOverlay && [viewOfLayerForFindOverlay layer] == layerForFindOverlay && [viewOfLayerForFindOverlay subviews].lastObject == view;
    state.containerViewFrameInLayerForFindOverlay = [view frame];
    state.layerForFindOverlayBounds = layerForFindOverlay ? [layerForFindOverlay bounds] : CGRectNull;
    state.containerViewIsUserInteractionEnabled = [view isUserInteractionEnabled];
    state.containerViewHidesAccessibilityElements = ![view isAccessibilityElement] && [view accessibilityElementsHidden];

    RetainPtr contentRootView { [view superview] };
    if (!isContentRootLayer([contentRootView layer]) || hasContentRootAncestor([contentRootView layer]))
        return;
    state.isInMainFrameContentRoot = true;
    RetainPtr siblings { [contentRootView subviews] };
    NSUInteger index { [siblings indexOfObject:view] };
    state.containerViewIsRightBelowDocumentOverlayRoot = index + 1 < [siblings count] && [siblings[index + 1].layer.name hasSuffix:@"Document overlay Container"];
    for (UIView *sibling in siblings.get()) {
        for (CALayer *sublayer in sibling.layer.sublayers) {
            if (![sublayer.name hasSuffix:@"Find overlay text indicator clip"])
                continue;
            ++state.textIndicatorLayerCount;
            state.textIndicatorIsInLastSubviewOfMainFrameContentRoot = sibling == [siblings lastObject];
        }
    }
}
#endif

static FindOverlayLayerState findOverlayLayerState(TestWKWebView *webView, CALayer *layer)
{
    RetainPtr superlayer { layer.superlayer };
    RetainPtr presentationLayer { layer.presentationLayer };
    FindOverlayLayerState state {
        .frameInSuperlayer = layer.frame,
        .superlayerBounds = superlayer ? [superlayer bounds] : CGRectNull,
        .isLastSublayerOfMainFrameContentRoot = isContentRootLayer(superlayer) && [superlayer sublayers].lastObject == layer && !hasContentRootAncestor(superlayer),
        .opacity = layer.opacity,
        .presentationOpacity = presentationLayer ? [presentationLayer opacity] : layer.opacity,
        .opacityAnimation = opacityAnimation(layer),
    };
    addPaintedTiles(layer, layer, state);
#if PLATFORM(IOS_FAMILY)
    addContainerViewState(webView, layer, state);
#else
    UNUSED_PARAM(webView);
#endif
    return state;
}

static void collectFindOverlayContainerLayers(CALayer *layer, Class overlayClass, Vector<RetainPtr<CALayer>>& layers)
{
    if ([layer isKindOfClass:overlayClass]) {
        layers.append(layer);
        return;
    }
    for (CALayer *sublayer in layer.sublayers)
        collectFindOverlayContainerLayers(sublayer, overlayClass, layers);
}

Vector<RetainPtr<CALayer>> findOverlayContainerLayers(TestWKWebView *webView)
{
    Vector<RetainPtr<CALayer>> layers;
    if (Class overlayClass = NSClassFromString(@"WKFindOverlayLayer"))
        collectFindOverlayContainerLayers(webView.layer, overlayClass, layers);
    return layers;
}

Vector<FindOverlayLayerState> findOverlayLayerStates(TestWKWebView *webView)
{
    return findOverlayContainerLayers(webView).map([webView](auto& layer) {
        return findOverlayLayerState(webView, layer);
    });
}

bool waitForFindOverlayLayer(TestWKWebView *webView, NOESCAPE const Function<bool(const FindOverlayLayerState&)>& predicate)
{
    return Util::waitFor([&] {
        auto layers { findOverlayLayerStates(webView) };
        return layers.size() == 1 && predicate(layers[0]);
    });
}

FindOverlayStatistics findOverlayStatistics(TestWKWebView *webView, std::optional<uint64_t> receivedCountRootFrameID)
{
    auto result { Box<RetainPtr<NSDictionary<NSString *, NSNumber *>>>::create() };
    auto receivedCount { Box<uint64_t>::create(0) };
    [webView _findOverlayStatisticsForTesting:makeBlockPtr([result, receivedCount, webView = RetainPtr { webView }, receivedCountRootFrameID](NSDictionary<NSString *, NSNumber *> *statistics) {
        if (receivedCountRootFrameID)
            *receivedCount = [[webView _receivedFindOverlayDataCountsByFrameForTesting][@(*receivedCountRootFrameID)] unsignedLongLongValue];
        *result = statistics;
    }).get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return !!*result;
    }));
    RetainPtr statistics { *result };
    auto count { [statistics](NSString *key) {
        return static_cast<uint64_t>([statistics.get()[key] unsignedLongLongValue]);
    } };
    return {
        .tileLayers = count(@"tileLayers"),
        .paintedTiles = count(@"paintedTiles"),
        .dimmingLayers = count(@"dimmingLayers"),
        .backingBytes = count(@"backingBytes"),
        .paintCount = count(@"paintCount"),
        .mappingPasses = count(@"mappingPasses"),
        .skippedUpdates = count(@"skippedUpdates"),
        .layerQueriesUnderLock = count(@"layerQueriesUnderLock"),
        .contentsScale = [statistics.get()[@"contentsScale"] doubleValue],
        .heldPaintCount = count(@"heldPaintCount"),
        .visibleTilesWerePaintedAtFadeIn = static_cast<bool>([statistics.get()[@"visibleTilesWerePaintedAtFadeIn"] boolValue]),
        .textIndicatorLayers = count(@"textIndicatorLayers"),
        .textIndicatorPaintCount = count(@"textIndicatorPaintCount"),
        .receivedTextIndicatorCount = count(@"receivedTextIndicatorCount"),
        .textIndicatorWasPaintedAtFadeIn = static_cast<bool>([statistics.get()[@"textIndicatorWasPaintedAtFadeIn"] boolValue]),
        .receivedFindOverlayDataCount = *receivedCount,
    };
}

FindOverlayStatistics waitForFindOverlayStatistics(TestWKWebView *webView, NOESCAPE const Function<bool(const FindOverlayStatistics&)>& predicate)
{
    FindOverlayStatistics statistics;
    EXPECT_TRUE(Util::waitFor([&] {
        statistics = findOverlayStatistics(webView);
        return predicate(statistics);
    }));
    return statistics;
}

CGFloat tileSizeInDocument(CGFloat deviceScale, CGFloat pageScale)
{
    CGFloat tilesPerPaintRect { 1 };
    while (tilesPerPaintRect < deviceScale)
        tilesPerPaintRect *= 2;
    return 512 / tilesPerPaintRect / pageScale;
}

unsigned tileCount(CGRect rect, CGFloat tileSize)
{
    auto tileIndex { [tileSize](CGFloat coordinate) {
        return static_cast<long>(std::floor(coordinate / tileSize));
    } };
    long columns { tileIndex(CGRectGetMaxX(rect) - 0.001) - tileIndex(CGRectGetMinX(rect)) + 1 };
    long rows { tileIndex(CGRectGetMaxY(rect) - 0.001) - tileIndex(CGRectGetMinY(rect)) + 1 };
    return static_cast<unsigned>(std::max(columns, 0l) * std::max(rows, 0l));
}

static void addLayerAndSublayers(CALayer *layer, NSHashTable<CALayer *> *layers)
{
    [layers addObject:layer];
    if (CALayer *mask = layer.mask)
        addLayerAndSublayers(mask, layers);
    for (CALayer *sublayer in layer.sublayers)
        addLayerAndSublayers(sublayer, layers);
}

static void addFindOverlayLayers(CALayer *layer, Class overlayClass, NSHashTable<CALayer *> *layers)
{
    if ([layer isKindOfClass:overlayClass]) {
        addLayerAndSublayers(layer, layers);
        return;
    }
    for (CALayer *sublayer in layer.sublayers)
        addFindOverlayLayers(sublayer, overlayClass, layers);
}

RetainPtr<NSHashTable<CALayer *>> findOverlayLayersHeldWeakly(TestWKWebView *webView)
{
    RetainPtr layers { [NSHashTable<CALayer *> weakObjectsHashTable] };
    @autoreleasepool {
        if (Class overlayClass = NSClassFromString(@"WKFindOverlayLayer"))
            addFindOverlayLayers(webView.layer, overlayClass, layers);
    }
    return layers;
}

NSUInteger liveLayerCount(NSHashTable<CALayer *> *layers)
{
    @autoreleasepool {
        [CATransaction flush];
        return layers.allObjects.count;
    }
}

#if !PLATFORM(WATCHOS)
Vector<FindOverlayTileSurface> findOverlayTileSurfaces(TestWKWebView *webView)
{
    Vector<FindOverlayTileSurface> tileSurfaces;
    @autoreleasepool {
        RetainPtr layers { findOverlayLayersHeldWeakly(webView) };
        for (CALayer *layer in [layers allObjects]) {
            RetainPtr<id> contents { layer.contents };
            if (!isFindOverlayTileLayer(layer) || !contents || CFGetTypeID(static_cast<CFTypeRef>(contents)) != IOSurfaceGetTypeID())
                continue;
            RetainPtr surface { static_cast<IOSurfaceRef>(contents.get()) };
            if (IOSurfaceGetWidth(surface) <= 1 || tileSurfaces.containsIf([&](auto& tileSurface) { return tileSurface.surface == surface; }))
                continue;
            tileSurfaces.append({ WTF::move(surface), [webView.layer convertRect:layer.bounds fromLayer:layer] });
        }
    }
    return tileSurfaces;
}

Vector<RetainPtr<IOSurfaceRef>> paintedTileSurfaces(TestWKWebView *webView)
{
    return findOverlayTileSurfaces(webView).map([](auto& tileSurface) {
        return tileSurface.surface;
    });
}

uint32_t purgeableState(IOSurfaceRef surface)
{
    uint32_t state { kIOSurfacePurgeableNonVolatile };
    IOSurfaceSetPurgeable(surface, kIOSurfacePurgeableKeepCurrent, &state);
    return state;
}

size_t volatileSurfaceCount(const Vector<RetainPtr<IOSurfaceRef>>& surfaces)
{
    size_t count { 0 };
    for (auto& surface : surfaces) {
        if (purgeableState(surface) != kIOSurfacePurgeableNonVolatile)
            ++count;
    }
    return count;
}

bool purgeSurfacesOnceVolatile(const Vector<RetainPtr<IOSurfaceRef>>& surfaces)
{
    if (!Util::waitFor([&] { return volatileSurfaceCount(surfaces) == surfaces.size(); }))
        return false;
    for (auto& surface : surfaces)
        IOSurfaceSetPurgeable(surface, kIOSurfacePurgeableEmpty, nullptr);
    return true;
}

// Drain an autorelease pool after each run so that autoreleased IOSurfaces can be released.
bool waitForSurfacesToBeReleased(const Vector<RetainPtr<IOSurfaceRef>>& surfaces)
{
    for (unsigned tries = 0; tries < 100; ++tries) {
        @autoreleasepool {
            Util::runFor(0.1_s);
        }
        if (std::ranges::all_of(surfaces, [](auto& surface) { return CFGetRetainCount(surface) == 1; }))
            return true;
    }
    return false;
}
#endif

void sortRectsByOrigin(Vector<CGRect>& rects)
{
    std::ranges::sort(rects, { }, [](auto& rect) {
        return std::pair { rect.origin.y, rect.origin.x };
    });
}

FindStateSnapshot FindStateSnapshot::capture(TestWKWebView *webView)
{
    FindStateSnapshot snapshot;
    Vector<unsigned> path;
    captureFrameFindStates(webView, [webView mainFrame], path, snapshot.frames);
    snapshot.textIndicatorRect = installedTextIndicatorRect(webView);
#if HAVE(UIFINDINTERACTION)
    snapshot.hasFindOverlayLayer = static_cast<bool>(webView._layerForFindOverlay);
#endif
#if PLATFORM(IOS_FAMILY)
    snapshot.contentOffset = webView.scrollView.contentOffset;
#endif
    return snapshot;
}

std::optional<FrameFindState> FindStateSnapshot::frame(const Vector<unsigned>& path) const
{
    auto it = std::ranges::find(frames, path, &FrameFindState::path);
    if (it == frames.end())
        return std::nullopt;
    return *it;
}

Vector<Vector<unsigned>> FindStateSnapshot::framesWithSelection() const
{
    Vector<Vector<unsigned>> result;
    for (auto& frame : frames) {
        if (!frame.selectedText.isEmpty())
            result.append(frame.path);
    }
    return result;
}

#if PLATFORM(IOS_FAMILY)

static void collectLayersNamed(CALayer *layer, NSString *name, Vector<RetainPtr<CALayer>>& layers)
{
    if ([layer.name isEqualToString:name])
        layers.append(layer);
    for (CALayer *sublayer in layer.sublayers)
        collectLayersNamed(sublayer, name, layers);
}

LayerTreeComposite compositeLayerTree(TestWKWebView *webView, FindOverlayInComposite findOverlayInComposite)
{
    LayerTreeComposite composite;
    RetainPtr webViewLayer { webView.layer };
    CGRect bounds { [webViewLayer bounds] };
    // Composite at the device scale the layers are drawn at so that tiles meet on whole pixels.
    composite.scale = std::max<CGFloat>(webView._overrideDeviceScaleFactor ?: webView.traitCollection.displayScale, 1);
    composite.width = static_cast<size_t>(std::ceil(CGRectGetWidth(bounds) * composite.scale));
    composite.height = static_cast<size_t>(std::ceil(CGRectGetHeight(bounds) * composite.scale));
    composite.pixels.fill(0, composite.width * composite.height * 4);

    RetainPtr colorSpace { adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceSRGB)) };
    RetainPtr context { adoptCF(CGBitmapContextCreate(composite.pixels.mutableSpan().data(), composite.width, composite.height, 8, composite.width * 4, colorSpace, static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder32Big))) };
    CGContextSetRGBFillColor(context, 1, 1, 1, 1);
    CGContextFillRect(context, CGRectMake(0, 0, composite.width, composite.height));
    CGContextTranslateCTM(context, 0, composite.height);
    CGContextScaleCTM(context, composite.scale, -composite.scale);
    CGContextTranslateCTM(context, -CGRectGetMinX(bounds), -CGRectGetMinY(bounds));

    // With site isolation, the text selection views of a cross-site iframe sit above the page.
    Vector<RetainPtr<UIView>> hiddenSelectionViews;
#if HAVE(UI_TEXT_SELECTION_DISPLAY_INTERACTION)
    if (UITextSelectionDisplayInteraction *selectionDisplay = webView.textSelectionDisplayInteraction) {
        RetainPtr selectionViews { adoptNS([[NSMutableArray alloc] initWithArray:selectionDisplay.handleViews]) };
        if (UIView *highlightView = selectionDisplay.highlightView)
            [selectionViews addObject:highlightView];
        if (UIView *cursorView = selectionDisplay.cursorView)
            [selectionViews addObject:cursorView];
        for (UIView *view in selectionViews.get()) {
            if (view.hidden)
                continue;
            view.hidden = YES;
            hiddenSelectionViews.append(view);
        }
    }
#endif
    // FindController's find overlay containers and find indicator sit outside WKWebView's layer for the find overlay.
    Vector<RetainPtr<CALayer>> excludedLayers;
    if (findOverlayInComposite == FindOverlayInComposite::Excluded) {
#if HAVE(UIFINDINTERACTION)
        if (CALayer *layerForFindOverlay = webView._layerForFindOverlay)
            excludedLayers.append(layerForFindOverlay);
#endif
        excludedLayers.appendVector(findOverlayContainerLayers(webView));
        collectLayersNamed(webViewLayer, @"Find overlay text indicator clip", excludedLayers);
    }
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (auto& layer : excludedLayers)
        [layer setHidden:YES];
    [webViewLayer renderInContext:context];
    for (auto& layer : excludedLayers)
        [layer setHidden:NO];
    [CATransaction commit];
    for (UIView *view : hiddenSelectionViews)
        view.hidden = NO;
    return composite;
}

LayerTreeComposite::MeanColor LayerTreeComposite::meanColorInRect(CGRect rectInWebView) const
{
    auto pixelIndex { [this](CGFloat coordinate, size_t pixelCount) {
        return static_cast<size_t>(std::clamp<CGFloat>(std::round(coordinate * scale), 0, pixelCount));
    } };
    size_t minX { pixelIndex(CGRectGetMinX(rectInWebView), width) };
    size_t maxX { pixelIndex(CGRectGetMaxX(rectInWebView), width) };
    size_t minY { pixelIndex(CGRectGetMinY(rectInWebView), height) };
    size_t maxY { pixelIndex(CGRectGetMaxY(rectInWebView), height) };
    if (minX >= maxX || minY >= maxY)
        return { };

    MeanColor mean;
    for (size_t y = minY; y < maxY; ++y) {
        for (size_t x = minX; x < maxX; ++x) {
            size_t index { (y * width + x) * 4 };
            mean.red += pixels[index];
            mean.green += pixels[index + 1];
            mean.blue += pixels[index + 2];
        }
    }
    double pixelCount { static_cast<double>((maxX - minX) * (maxY - minY)) };
    mean.red /= pixelCount;
    mean.green /= pixelCount;
    mean.blue /= pixelCount;
    return mean;
}

RetainPtr<WKWebViewConfiguration> configurationForLayerTreeComposite(RetainPtr<WKWebViewConfiguration> configuration)
{
    if (!configuration)
        configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    // On visionOS, layers that draw with display lists have no IOSurface contents to composite.
    setFeatureEnabled(configuration, @"UseCGDisplayListsForDOMRendering", false);
    return configuration;
}

static NSString *clientRectsScript(NSString *text, unsigned occurrence)
{
    RetainPtr textAsJSONArray { adoptNS([[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:@[ text ] options:0 error:nil] encoding:NSUTF8StringEncoding]) };
    return [NSString stringWithFormat:@"(() => {"
        "const [text] = %@;"
        "let occurrence = %u;"
        "const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);"
        "while (walker.nextNode()) {"
        "    for (let offset = walker.currentNode.data.indexOf(text); offset >= 0; offset = walker.currentNode.data.indexOf(text, offset + text.length)) {"
        "        if (occurrence--)"
        "            continue;"
        "        const range = document.createRange();"
        "        range.setStart(walker.currentNode, offset);"
        "        range.setEnd(walker.currentNode, offset + text.length);"
        "        return [...range.getClientRects()].filter(rect => rect.width && rect.height).map(rect => [rect.x, rect.y, rect.width, rect.height]);"
        "    }"
        "}"
        "return [];"
        "})()", textAsJSONArray.get(), occurrence];
}

static NSString *childFrameContentBoxScript(unsigned childIndex)
{
    return [NSString stringWithFormat:@"(() => {"
        "const frame = document.querySelectorAll('iframe')[%u];"
        "const box = frame.getBoundingClientRect();"
        "const scale = frame.offsetWidth ? box.width / frame.offsetWidth : 1;"
        "const style = getComputedStyle(frame);"
        "return [box.x + (frame.clientLeft + parseFloat(style.paddingLeft)) * scale, box.y + (frame.clientTop + parseFloat(style.paddingTop)) * scale, scale];"
        "})()", childIndex];
}

static Vector<RetainPtr<WKFrameInfo>> framesOnPath(TestWKWebView *webView, const Vector<unsigned>& framePath)
{
    Vector<RetainPtr<WKFrameInfo>> frames;
    RetainPtr<_WKFrameTreeNode> node { [webView mainFrame] };
    frames.append([node info]);
    for (auto childIndex : framePath) {
        node = [node childFrames][childIndex];
        frames.append([node info]);
    }
    return frames;
}

static Vector<CGRect> clientRectsInWebView(TestWKWebView *webView, const Vector<unsigned>& framePath, const Vector<RetainPtr<WKFrameInfo>>& frames, Vector<CGRect>&& rects)
{
    for (size_t depth = framePath.size(); depth; --depth) {
        RetainPtr<NSArray<NSNumber *>> contentBoxOriginAndScale { [webView objectByEvaluatingJavaScript:childFrameContentBoxScript(framePath[depth - 1]) inFrame:frames[depth - 1]] };
        CGFloat originX { static_cast<CGFloat>(contentBoxOriginAndScale[0].doubleValue) };
        CGFloat originY { static_cast<CGFloat>(contentBoxOriginAndScale[1].doubleValue) };
        CGFloat scale { static_cast<CGFloat>(contentBoxOriginAndScale[2].doubleValue) };
        for (auto& rect : rects)
            rect = CGRectMake(originX + CGRectGetMinX(rect) * scale, originY + CGRectGetMinY(rect) * scale, CGRectGetWidth(rect) * scale, CGRectGetHeight(rect) * scale);
    }

    RetainPtr<NSArray<NSNumber *>> scrollPositionValues { [webView objectByEvaluatingJavaScript:@"[scrollX, scrollY]" inFrame:frames.first()] };
    CGPoint mainFrameScrollPosition { CGPointMake(scrollPositionValues[0].doubleValue, scrollPositionValues[1].doubleValue) };
    RetainPtr contentViewLayer { webView.textInputContentView.layer };
    RetainPtr webViewLayer { webView.layer };
    return rects.map([contentViewLayer, webViewLayer, mainFrameScrollPosition](auto& rect) {
        CGRect rectInContentView { CGRectOffset(rect, mainFrameScrollPosition.x, mainFrameScrollPosition.y) };
        return [contentViewLayer convertRect:rectInContentView toLayer:webViewLayer];
    });
}

Vector<CGRect> matchRectsInWebView(TestWKWebView *webView, const Vector<unsigned>& framePath, NSString *text, unsigned occurrence)
{
    auto frames { framesOnPath(webView, framePath) };
    RetainPtr<NSArray<NSArray<NSNumber *> *>> clientRects { [webView objectByEvaluatingJavaScript:clientRectsScript(text, occurrence) inFrame:frames.last()] };
    Vector<CGRect> matchRects;
    for (NSArray<NSNumber *> *clientRect in clientRects.get())
        matchRects.append(CGRectMake(clientRect[0].doubleValue, clientRect[1].doubleValue, clientRect[2].doubleValue, clientRect[3].doubleValue));
    return clientRectsInWebView(webView, framePath, frames, WTF::move(matchRects));
}

CGPoint clientPointInWebView(TestWKWebView *webView, const Vector<unsigned>& framePath, CGPoint pointInFrame)
{
    auto frames { framesOnPath(webView, framePath) };
    return clientRectsInWebView(webView, framePath, frames, { CGRectMake(pointInFrame.x, pointInFrame.y, 0, 0) })[0].origin;
}

#if HAVE(UIFINDINTERACTION)
static void addWebProcessFindOverlayLayerCountWithContents(CALayer *layer, Class containerClass, unsigned& count)
{
    if (containerClass && [layer isKindOfClass:containerClass])
        return;
    if (layer.contents)
        ++count;
    for (CALayer *sublayer in layer.sublayers)
        addWebProcessFindOverlayLayerCountWithContents(sublayer, containerClass, count);
}

unsigned webProcessFindOverlayLayerCountWithContents(TestWKWebView *webView)
{
    unsigned count { 0 };
    if (CALayer *layer = webView._layerForFindOverlay)
        addWebProcessFindOverlayLayerCountWithContents(layer, NSClassFromString(@"WKFindOverlayLayer"), count);
    return count;
}

static void setFindOverlayContainersHidden(CALayer *layer, Class containerClass, bool hidden)
{
    if (!containerClass)
        return;
    if ([layer isKindOfClass:containerClass]) {
        layer.hidden = hidden;
        return;
    }
    for (CALayer *sublayer in layer.sublayers)
        setFindOverlayContainersHidden(sublayer, containerClass, hidden);
}

bool webProcessFindOverlayIsTransparent(TestWKWebView *webView)
{
    RetainPtr layer { webView._layerForFindOverlay };
    if (!layer)
        return true;

    CGFloat scale { std::max<CGFloat>(webView.traitCollection.displayScale, 1) };
    CGRect bounds { [layer bounds] };
    size_t width { static_cast<size_t>(std::ceil(CGRectGetWidth(bounds) * scale)) };
    size_t height { static_cast<size_t>(std::ceil(CGRectGetHeight(bounds) * scale)) };
    if (!width || !height)
        return true;

    Vector<uint8_t> pixels;
    pixels.fill(0, width * height * 4);
    RetainPtr colorSpace { adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceSRGB)) };
    RetainPtr context { adoptCF(CGBitmapContextCreate(pixels.mutableSpan().data(), width, height, 8, width * 4, colorSpace, static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder32Big))) };
    CGContextTranslateCTM(context, 0, height);
    CGContextScaleCTM(context, scale, -scale);
    CGContextTranslateCTM(context, -CGRectGetMinX(bounds), -CGRectGetMinY(bounds));
    Class containerClass { NSClassFromString(@"WKFindOverlayLayer") };
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    setFindOverlayContainersHidden(layer, containerClass, true);
    [layer renderInContext:context];
    setFindOverlayContainersHidden(layer, containerClass, false);
    [CATransaction commit];
    for (size_t index = 3; index < pixels.size(); index += 4) {
        if (pixels[index])
            return false;
    }
    return true;
}
#endif

#endif // PLATFORM(IOS_FAMILY)

} // namespace TestWebKitAPI
