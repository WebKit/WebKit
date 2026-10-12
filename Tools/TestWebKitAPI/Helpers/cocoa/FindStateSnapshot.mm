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

#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKFrameTreeNode.h>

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
        CAAnimation *animation { [layer animationForKey:key] };
        if (![animation isKindOfClass:CABasicAnimation.class])
            continue;
        CABasicAnimation *basicAnimation { static_cast<CABasicAnimation *>(animation) };
        if (![basicAnimation.keyPath isEqualToString:@"opacity"])
            continue;

        return FindOverlayLayerState::OpacityAnimation {
            .toValue = [basicAnimation.toValue floatValue],
            .duration = basicAnimation.duration,
            .timingFunctionControlPoints = timingFunctionControlPoints(basicAnimation.timingFunction),
            .timeSinceBegin = [layer convertTime:CACurrentMediaTime() fromLayer:nil] - basicAnimation.beginTime,
        };
    }
    return std::nullopt;
}

static bool isPaintedTile(CALayer *layer)
{
    if (![layer.name isEqualToString:@"Find overlay tile"])
        return false;
    id contents { layer.contents };
    if (!contents || CFGetTypeID(static_cast<CFTypeRef>(contents)) != IOSurfaceGetTypeID())
        return false;
    auto surface { static_cast<IOSurfaceRef>(contents) };
    return IOSurfaceGetWidth(surface) > 1 || IOSurfaceGetHeight(surface) > 1;
}

static void addPaintedTiles(CALayer *layer, FindOverlayLayerState& state)
{
    for (CALayer *sublayer in layer.sublayers) {
        if ([sublayer.name isEqualToString:@"Find overlay plane"]) {
            addPaintedTiles(sublayer, state);
            continue;
        }
        if (!isPaintedTile(sublayer))
            continue;
        state.tileContentsScales.append(sublayer.contentsScale);
        state.tileContentsByteCount += contentsByteCount(sublayer.contents);
    }
}

static bool dimsPlaneTwice(CALayer *layer)
{
    Vector<CGRect> planeFrames;
    Vector<CGRect> dimmingFrames;
    for (CALayer *sublayer in layer.sublayers) {
        if ([sublayer.name isEqualToString:@"Find overlay plane"])
            planeFrames.append(sublayer.frame);
        else if ([sublayer.name isEqualToString:@"Find overlay dimming"] || ([sublayer.name isEqualToString:@"Find overlay tile"] && sublayer.contents && !isPaintedTile(sublayer)))
            dimmingFrames.append(sublayer.frame);
    }
    return std::ranges::any_of(planeFrames, [&](auto& planeFrame) {
        return std::ranges::any_of(dimmingFrames, [&](auto& dimmingFrame) {
            auto overlap { CGRectIntersection(planeFrame, dimmingFrame) };
            return !CGRectIsNull(overlap) && CGRectGetWidth(overlap) > 0.01 && CGRectGetHeight(overlap) > 0.01;
        });
    });
}

static FindOverlayLayerState findOverlayLayerState(CALayer *layer)
{
    CALayer *superlayer { layer.superlayer };
    CALayer *presentationLayer { layer.presentationLayer };
    FindOverlayLayerState state {
        .frameInSuperlayer = layer.frame,
        .superlayerBounds = superlayer ? superlayer.bounds : CGRectNull,
        .isLastSublayerOfMainFrameContentRoot = isContentRootLayer(superlayer) && superlayer.sublayers.lastObject == layer && !hasContentRootAncestor(superlayer),
        .opacity = layer.opacity,
        .presentationOpacity = presentationLayer ? presentationLayer.opacity : layer.opacity,
        .opacityAnimation = opacityAnimation(layer),
    };
    addPaintedTiles(layer, state);
    state.dimsPlaneTwice = dimsPlaneTwice(layer);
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

} // namespace TestWebKitAPI
