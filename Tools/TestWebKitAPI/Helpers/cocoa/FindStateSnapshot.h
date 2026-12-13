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

#pragma once

#ifdef __cplusplus

#import <CoreGraphics/CoreGraphics.h>
#import <wtf/RetainPtr.h>
#import <wtf/Vector.h>
#import <wtf/text/WTFString.h>

@class CALayer;
@class CAMediaTimingFunction;
@class NSString;
@class TestWKWebView;
@class WKFrameInfo;
@class WKWebViewConfiguration;

namespace TestWebKitAPI {

struct FrameFindState {
    Vector<unsigned> path; // Child indices from the main frame; the main frame's path is empty.
    String selectedText;
    CGPoint scrollPosition { };
    bool hasFocus { false };
};

#if PLATFORM(MAC)
struct FindOverlayLayerState {
    struct OpacityAnimation {
        float toValue { 0 };
        CFTimeInterval duration { 0 };
        std::array<float, 4> timingFunctionControlPoints { };
        CFTimeInterval timeSinceBegin { 0 };
    };

    CGRect frameInSuperlayer { CGRectNull };
    CGRect superlayerBounds { CGRectNull };
    bool isLastSublayerOfMainFrameContentRoot { false };
    float opacity { 0 };
    float presentationOpacity { 0 };
    std::optional<OpacityAnimation> opacityAnimation;
    // Only tiles that have their own painted surface.
    Vector<CGFloat> tileContentsScales;
    size_t tileContentsByteCount { 0 };
};

Vector<FindOverlayLayerState> findOverlayLayerStates(TestWKWebView *);
bool isFindOverlayTileLayer(CALayer *);
std::array<float, 4> timingFunctionControlPoints(CAMediaTimingFunction *);
#endif

struct FindStateSnapshot {
    Vector<FrameFindState> frames;
    CGRect textIndicatorRect { CGRectNull }; // In web view layer coordinates; CGRectNull unless an indicator layer is installed.
#if HAVE(UIFINDINTERACTION)
    bool hasFindOverlayLayer { false };
#endif
#if PLATFORM(IOS_FAMILY)
    CGPoint contentOffset { };
#endif

    static FindStateSnapshot capture(TestWKWebView *);

    std::optional<FrameFindState> frame(const Vector<unsigned>& path) const;
    Vector<Vector<unsigned>> framesWithSelection() const;
};

CGRect installedTextIndicatorRect(TestWKWebView *);

// The web view needs the WebProcessPlugInWithInternals bundle.
unsigned textMatchMarkerCountInFrame(TestWKWebView *, WKFrameInfo *);

void setFindOverlayInUIProcessEnabled(WKWebViewConfiguration *, bool);
RetainPtr<WKWebViewConfiguration> configurationWithFindOverlayInUIProcess(RetainPtr<WKWebViewConfiguration> = nil);
uint64_t frameIdentifier(WKFrameInfo *);

NSDictionary<NSString *, id> *findMatchRectsEntry(TestWKWebView *, uint64_t frameID);
Vector<CGRect> findMatchRectsInPayloadOrder(TestWKWebView *, uint64_t frameID);
Vector<CGRect> findMatchRects(TestWKWebView *, uint64_t frameID);
CGRect firstFindMatchRect(TestWKWebView *, uint64_t frameID);
uint64_t findMatchRectsGeneration(TestWKWebView *, uint64_t frameID);
unsigned receivedFindOverlayDataCount(TestWKWebView *, uint64_t frameID);
unsigned long long findMatchRectsLayerID(TestWKWebView *, uint64_t frameID);
bool waitForFindMatchRectCount(TestWKWebView *, uint64_t frameID, size_t count);
bool rectsAreNearlyEqual(CGRect, CGRect);

// For a page with one match in the main frame and one in its first child.
bool waitForRectsInEachRootFrame(TestWKWebView *);

NSArray<NSArray<NSNumber *> *> *visibleMatchCenters(TestWKWebView *, WKFrameInfo *, NSString *elementID, NSString *query);
size_t visibleMatchCountWithoutRect(NSArray<NSArray<NSNumber *> *> *centers, const Vector<CGRect>& rects);

#if PLATFORM(IOS_FAMILY)

// Window snapshots are blank in the iOS simulator.
struct LayerTreeComposite {
    struct MeanColor {
        double red { 0 };
        double green { 0 };
        double blue { 0 };
    };

    Vector<uint8_t> pixels;
    size_t width { 0 };
    size_t height { 0 };
    CGFloat scale { 1 };

    MeanColor meanColorInRect(CGRect rectInWebView) const;
};

LayerTreeComposite compositeLayerTree(TestWKWebView *);
RetainPtr<WKWebViewConfiguration> configurationForLayerTreeComposite();
Vector<CGRect> matchRectsInWebView(TestWKWebView *, const Vector<unsigned>& framePath, NSString *text, unsigned occurrence = 0);

#endif // PLATFORM(IOS_FAMILY)

} // namespace TestWebKitAPI

#endif // __cplusplus
