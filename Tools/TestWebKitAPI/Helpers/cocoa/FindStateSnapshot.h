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
#import <Foundation/Foundation.h>
#import <IOSurface/IOSurfaceRef.h>
#import <wtf/Function.h>
#import <wtf/MonotonicTime.h>
#import <wtf/RetainPtr.h>
#import <wtf/Vector.h>
#import <wtf/text/WTFString.h>

@class CALayer;
@class CAMediaTimingFunction;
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
    bool isInLayerForFindOverlay { false };
    bool containerViewIsLastSubviewOfLayerForFindOverlay { false };
    CGRect containerViewFrameInLayerForFindOverlay { CGRectNull };
    CGRect layerForFindOverlayBounds { CGRectNull };
    bool containerViewIsUserInteractionEnabled { true };
    bool containerViewHidesAccessibilityElements { false };
    bool isInMainFrameContentRoot { false };
    bool containerViewIsRightBelowDocumentOverlayRoot { false };
    Vector<String> animationKeys;
    // Also counts FindController's find indicator in its own view in the main frame's root contents view.
    unsigned textIndicatorLayerCount { 0 };
    bool textIndicatorIsLastSublayer { false };
    bool textIndicatorIsInLastSubviewOfMainFrameContentRoot { false };
};

// Window captures can lag the presentation layer, so the finished fade must also be removed.
inline bool findOverlayHasFadedIn(const FindOverlayLayerState& layer)
{
    return layer.opacity == 1 && layer.presentationOpacity >= 0.999 && !layer.opacityAnimation;
}

Vector<RetainPtr<CALayer>> findOverlayContainerLayers(TestWKWebView *);
Vector<FindOverlayLayerState> findOverlayLayerStates(TestWKWebView *);
bool isFindOverlayTileLayer(CALayer *);
bool waitForFindOverlayLayer(TestWKWebView *, NOESCAPE const Function<bool(const FindOverlayLayerState&)>&);
std::array<float, 4> timingFunctionControlPoints(CAMediaTimingFunction *);

void pauseFindOverlayFade(CALayer *);
void resumeFindOverlayFade(CALayer *);

struct FindOverlayStatistics {
    uint64_t tileLayers { 0 };
    uint64_t paintedTiles { 0 };
    uint64_t dimmingLayers { 0 };
    uint64_t backingBytes { 0 };
    uint64_t paintCount { 0 };
    uint64_t mappingPasses { 0 };
    uint64_t skippedUpdates { 0 };
    uint64_t layerQueriesUnderLock { 0 };
    double contentsScale { 0 };
    uint64_t heldPaintCount { 0 };
    bool visibleTilesWerePaintedAtFadeIn { false };
    uint64_t textIndicatorLayers { 0 };
    uint64_t textIndicatorPaintCount { 0 };
    uint64_t receivedTextIndicatorCount { 0 };
    bool textIndicatorWasPaintedAtFadeIn { false };
    uint64_t receivedFindOverlayDataCount { 0 };

    uint64_t updatesUnderLock() const { return mappingPasses + skippedUpdates; }
};

FindOverlayStatistics findOverlayStatistics(TestWKWebView *, std::optional<uint64_t> receivedCountRootFrameID = std::nullopt);
FindOverlayStatistics waitForFindOverlayStatistics(TestWKWebView *, NOESCAPE const Function<bool(const FindOverlayStatistics&)>&);

CGFloat tileSizeInDocument(CGFloat deviceScale, CGFloat pageScale);
unsigned tileCount(CGRect, CGFloat tileSize);
inline constexpr CGFloat holeDecorationOutset { 4 };

// With accelerated drawing, the web process draws ring edges slightly differently from the UI process's CPU drawing.
inline constexpr int maximumRasterizerDifference { 32 };
inline constexpr size_t maximumDifferingPixelPercentage { 3 };

RetainPtr<NSHashTable<CALayer *>> findOverlayLayersHeldWeakly(TestWKWebView *);
NSUInteger liveLayerCount(NSHashTable<CALayer *> *);

#if !PLATFORM(WATCHOS)
struct FindOverlayTileSurface {
    RetainPtr<IOSurfaceRef> surface;
    CGRect frameInWebView { CGRectNull };
};

Vector<FindOverlayTileSurface> findOverlayTileSurfaces(TestWKWebView *);
Vector<RetainPtr<IOSurfaceRef>> paintedTileSurfaces(TestWKWebView *);
uint32_t purgeableState(IOSurfaceRef);
size_t volatileSurfaceCount(const Vector<RetainPtr<IOSurfaceRef>>&);
bool purgeSurfacesOnceVolatile(const Vector<RetainPtr<IOSurfaceRef>>&);
bool waitForSurfacesToBeReleased(const Vector<RetainPtr<IOSurfaceRef>>&);
#endif
void sortRectsByOrigin(Vector<CGRect>&);

bool waitUntil(MonotonicTime deadline, NOESCAPE const Function<bool()>& predicate);
void killProcessAndWaitForExit(pid_t);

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

int channelValueBlendedWithFindOverlayColor(int channelValue);

// The web view needs the WebProcessPlugInWithInternals bundle.
unsigned textMatchMarkerCountInFrame(TestWKWebView *, WKFrameInfo *);

// Also cancels each contextmenu event.
void countMouseEvents(TestWKWebView *, WKFrameInfo *);
int mouseDownEventCount(TestWKWebView *, WKFrameInfo *);
int contextMenuEventCount(TestWKWebView *, WKFrameInfo *);

enum class DocumentOverlayInstallOrder : bool { BeforeFind, AfterFind };

RetainPtr<WKWebViewConfiguration> configurationWithInternals();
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

enum class FindOverlayInComposite : bool { Included, Excluded };
LayerTreeComposite compositeLayerTree(TestWKWebView *, FindOverlayInComposite = FindOverlayInComposite::Included);
RetainPtr<WKWebViewConfiguration> configurationForLayerTreeComposite(RetainPtr<WKWebViewConfiguration> = nil);
Vector<CGRect> matchRectsInWebView(TestWKWebView *, const Vector<unsigned>& framePath, NSString *text, unsigned occurrence = 0);
CGPoint clientPointInWebView(TestWKWebView *, const Vector<unsigned>& framePath, CGPoint pointInFrame);

#if HAVE(UIFINDINTERACTION)
unsigned webProcessFindOverlayLayerCountWithContents(TestWKWebView *);
bool webProcessFindOverlayIsTransparent(TestWKWebView *);
#endif

#endif // PLATFORM(IOS_FAMILY)

} // namespace TestWebKitAPI

#endif // __cplusplus
