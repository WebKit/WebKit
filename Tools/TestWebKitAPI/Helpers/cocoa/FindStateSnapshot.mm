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
#import <WebKit/WKFrameInfo.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKWebViewConfiguration.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFrameHandle.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

#if PLATFORM(MAC)
#import <IOSurface/IOSurfaceRef.h>
#import <QuartzCore/QuartzCore.h>
#endif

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

#if PLATFORM(MAC)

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
    if (typeID == IOSurfaceGetTypeID())
        return IOSurfaceGetAllocSize(static_cast<IOSurfaceRef>(contents));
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

// The overlay's TileController names its tiles by their position.
bool isFindOverlayTileLayer(CALayer *layer)
{
    return [layer.name hasPrefix:@"tile at "];
}

static bool isPaintedTile(CALayer *layer)
{
    if (!isFindOverlayTileLayer(layer))
        return false;
    RetainPtr<id> contents { layer.contents };
    if (!contents || CFGetTypeID(static_cast<CFTypeRef>(contents)) != IOSurfaceGetTypeID())
        return false;
    auto surface { static_cast<IOSurfaceRef>(contents.get()) };
    return IOSurfaceGetWidth(surface) > 1 || IOSurfaceGetHeight(surface) > 1;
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

static FindOverlayLayerState findOverlayLayerState(CALayer *layer)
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
    return state;
}

static void collectFindOverlayLayerStates(CALayer *layer, Class overlayClass, Vector<FindOverlayLayerState>& states)
{
    if ([layer isKindOfClass:overlayClass]) {
        states.append(findOverlayLayerState(layer));
        return;
    }
    for (CALayer *sublayer in layer.sublayers)
        collectFindOverlayLayerStates(sublayer, overlayClass, states);
}

Vector<FindOverlayLayerState> findOverlayLayerStates(TestWKWebView *webView)
{
    Vector<FindOverlayLayerState> states;
    if (Class overlayClass = NSClassFromString(@"WKFindOverlayLayer"))
        collectFindOverlayLayerStates(webView.layer, overlayClass, states);
    return states;
}

#endif // PLATFORM(MAC)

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

LayerTreeComposite compositeLayerTree(TestWKWebView *webView)
{
    LayerTreeComposite composite;
    RetainPtr webViewLayer { webView.layer };
    CGRect bounds { [webViewLayer bounds] };
    composite.scale = std::max<CGFloat>(webView.traitCollection.displayScale, 1);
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
    [webViewLayer renderInContext:context];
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

RetainPtr<WKWebViewConfiguration> configurationForLayerTreeComposite()
{
    RetainPtr configuration { adoptNS([[WKWebViewConfiguration alloc] init]) };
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

Vector<CGRect> matchRectsInWebView(TestWKWebView *webView, const Vector<unsigned>& framePath, NSString *text, unsigned occurrence)
{
    Vector<RetainPtr<WKFrameInfo>> framesOnPath;
    RetainPtr<_WKFrameTreeNode> node { [webView mainFrame] };
    framesOnPath.append([node info]);
    for (auto childIndex : framePath) {
        node = [node childFrames][childIndex];
        framesOnPath.append([node info]);
    }

    RetainPtr<NSArray<NSArray<NSNumber *> *>> clientRects { [webView objectByEvaluatingJavaScript:clientRectsScript(text, occurrence) inFrame:framesOnPath.last()] };
    Vector<CGRect> matchRects;
    for (NSArray<NSNumber *> *clientRect in clientRects.get())
        matchRects.append(CGRectMake(clientRect[0].doubleValue, clientRect[1].doubleValue, clientRect[2].doubleValue, clientRect[3].doubleValue));

    for (size_t depth = framePath.size(); depth; --depth) {
        RetainPtr<NSArray<NSNumber *>> contentBoxOriginAndScale { [webView objectByEvaluatingJavaScript:childFrameContentBoxScript(framePath[depth - 1]) inFrame:framesOnPath[depth - 1]] };
        CGFloat originX { static_cast<CGFloat>(contentBoxOriginAndScale[0].doubleValue) };
        CGFloat originY { static_cast<CGFloat>(contentBoxOriginAndScale[1].doubleValue) };
        CGFloat scale { static_cast<CGFloat>(contentBoxOriginAndScale[2].doubleValue) };
        for (auto& matchRect : matchRects)
            matchRect = CGRectMake(originX + CGRectGetMinX(matchRect) * scale, originY + CGRectGetMinY(matchRect) * scale, CGRectGetWidth(matchRect) * scale, CGRectGetHeight(matchRect) * scale);
    }

    RetainPtr<NSArray<NSNumber *>> scrollPositionValues { [webView objectByEvaluatingJavaScript:@"[scrollX, scrollY]" inFrame:framesOnPath.first()] };
    CGPoint mainFrameScrollPosition { CGPointMake(scrollPositionValues[0].doubleValue, scrollPositionValues[1].doubleValue) };
    RetainPtr contentViewLayer { webView.textInputContentView.layer };
    RetainPtr webViewLayer { webView.layer };
    return matchRects.map([contentViewLayer, webViewLayer, mainFrameScrollPosition](auto& matchRect) {
        CGRect matchRectInContentView { CGRectOffset(matchRect, mainFrameScrollPosition.x, mainFrameScrollPosition.y) };
        return [contentViewLayer convertRect:matchRectInContentView toLayer:webViewLayer];
    });
}

#endif // PLATFORM(IOS_FAMILY)

} // namespace TestWebKitAPI
