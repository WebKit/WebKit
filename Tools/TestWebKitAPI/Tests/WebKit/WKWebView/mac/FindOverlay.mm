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

#if PLATFORM(MAC)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/CGImagePixelReader.h"
#import "Helpers/cocoa/FindCAPITester.h"
#import "Helpers/cocoa/FindStateSnapshot.h"
#import "Helpers/cocoa/FindTestFixtures.h"
#import "Helpers/cocoa/PrivateFindSPITester.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/TextFinderTester.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import "Helpers/mac/WKWebViewForTestingImmediateActions.h"
#import "SyntheticNSEvent.h"
#import <IOSurface/IOSurfaceRef.h>
#import <QuartzCore/QuartzCore.h>
#import <WebCore/Color.h>
#import <WebCore/PageOverlay.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKPage.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFindDelegate.h>
#import <WebKit/_WKFrameHandle.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <WebKit/_WKInspector.h>
#import <signal.h>
#import <wtf/BlockPtr.h>
#import <wtf/Box.h>
#import <wtf/MonotonicTime.h>
#import <wtf/RetainPtr.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/StringBuilder.h>

#if ENABLE(UNIFIED_PDF)
#import "Helpers/cocoa/PDFTestHelpers.h"
#endif

@interface FindOverlayFindDelegate : NSObject <_WKFindDelegate>
@property (nonatomic, copy) void (^didFindMatchesHandler)(void);
@property (nonatomic, readonly) NSUInteger callbackCount;
@property (nonatomic, readonly) NSUInteger matchCount;
@property (nonatomic, readonly) NSString *lastString;
@property (nonatomic, readonly) NSUInteger countCallbackCount;
@property (nonatomic, readonly) NSUInteger countedMatchCount;
@end

@implementation FindOverlayFindDelegate {
    RetainPtr<NSString> _lastString;
}

- (NSString *)lastString
{
    return _lastString.get();
}

- (void)recordMatches:(NSUInteger)matches forString:(NSString *)string
{
    ++_callbackCount;
    _matchCount = matches;
    _lastString = adoptNS([string copy]);
}

- (void)_webView:(WKWebView *)webView didFindMatches:(NSUInteger)matches forString:(NSString *)string withMatchIndex:(NSInteger)matchIndex
{
    [self recordMatches:matches forString:string];
    if (_didFindMatchesHandler)
        _didFindMatchesHandler();
}

- (void)_webView:(WKWebView *)webView didFailToFindString:(NSString *)string
{
    [self recordMatches:0 forString:string];
}

- (void)_webView:(WKWebView *)webView didCountMatches:(NSUInteger)matches forString:(NSString *)string
{
    ++_countCallbackCount;
    _countedMatchCount = matches;
}

@end

@interface WKWebView ()
- (WKPageRef)_pageForTesting;
@end

@interface FindOverlayPointerLockDelegate : NSObject <WKUIDelegatePrivate>
@property (nonatomic, readonly) bool didRequestPointerLock;
@property (nonatomic, readonly) bool didLosePointerLock;
@end

@implementation FindOverlayPointerLockDelegate

- (void)_webViewDidRequestPointerLock:(WKWebView *)webView completionHandler:(void (^)(BOOL))completionHandler
{
    completionHandler(YES);
    _didRequestPointerLock = true;
}

- (void)_webViewDidLosePointerLock:(WKWebView *)webView
{
    _didLosePointerLock = true;
}

@end

namespace TestWebKitAPI {

class FindOverlay : public ::testing::TestWithParam<SiteIsolation> {
protected:
    enum class Expected : uint8_t { Dim, White, Shadow };
    struct PixelSample {
        ASCIILiteral description;
        CGPoint point;
        Expected expected;
    };

    using RGB = std::array<int, 3>;

    // Without waiting for the window server to render, a capture is quick enough to sample the window while commits keep coming.
    enum class WaitsForWindowRendering : bool { No, Yes };

    static constexpr Seconds captureTimeout { 2_s };

    class WindowCapture {
        WTF_MAKE_NONCOPYABLE(WindowCapture);
    public:
        explicit WindowCapture(TestWKWebView *webView, WaitsForWindowRendering waitsForWindowRendering = WaitsForWindowRendering::Yes, MonotonicTime deadline = MonotonicTime::now() + captureTimeout)
            : m_webView(webView)
            , m_scale([[webView window] backingScaleFactor])
            , m_windowHeight(NSHeight([[webView window] frame]))
        {
            if (RetainPtr image { windowSnapshot(webView, waitsForWindowRendering, deadline) })
                m_reader = makeUnique<CGImagePixelReader>(image.get());
        }

        explicit operator bool() const { return !!m_reader; }

        // Averaged over the device pixels of a one point square so that values hold at device scales 1 and 2.
        RGB color(CGPoint pointInView) const
        {
            auto [left, top] { devicePixel(pointInView) };
            long scale { std::lround(m_scale) };
            if (!m_reader || left < 0 || top < 0 || left + scale > static_cast<long>(m_reader->width()) || top + scale > static_cast<long>(m_reader->height()))
                return { -1, -1, -1 };

            std::array<long, 3> sum { };
            for (long y = top; y < top + scale; ++y) {
                for (long x = left; x < left + scale; ++x) {
                    auto srgb { m_reader->at(static_cast<unsigned>(x), static_cast<unsigned>(y)).tryGetAsSRGBABytes() };
                    if (!srgb)
                        continue;
                    auto resolvedColor { srgb->resolved() };
                    sum[0] += resolvedColor.red;
                    sum[1] += resolvedColor.green;
                    sum[2] += resolvedColor.blue;
                }
            }
            auto average { [scale](long channelSum) {
                return static_cast<int>(std::lround(static_cast<double>(channelSum) / (scale * scale)));
            } };
            return { average(sum[0]), average(sum[1]), average(sum[2]) };
        }

        int red(CGPoint pointInView) const { return color(pointInView)[0]; }

        int maximumRed(CGRect rectInView) const
        {
            auto [left, top] { devicePixel(rectInView.origin) };
            long right { left + std::lround(CGRectGetWidth(rectInView) * m_scale) };
            long bottom { top + std::lround(CGRectGetHeight(rectInView) * m_scale) };
            int maximum { -1 };
            for (long y = std::max(top, 0l); y < std::min(bottom, height()); ++y) {
                for (long x = std::max(left, 0l); x < std::min(right, width()); ++x)
                    maximum = std::max(maximum, redAtDevicePixel(x, y));
            }
            return maximum;
        }

        Vector<RGB> devicePixelColors(CGRect rectInView) const
        {
            auto [left, top] { devicePixel(rectInView.origin) };
            long right { left + std::lround(CGRectGetWidth(rectInView) * m_scale) };
            long bottom { top + std::lround(CGRectGetHeight(rectInView) * m_scale) };
            Vector<RGB> colors;
            for (long y = top; y < bottom; ++y) {
                for (long x = left; x < right; ++x)
                    colors.append(colorAtDevicePixel(x, y));
            }
            return colors;
        }

        bool showsHole(CGRect matchRectInView) const
        {
            int dimBesideMatch { red(CGPointMake(CGRectGetMaxX(matchRectInView) + 6, CGRectGetMidY(matchRectInView))) };
            return dimBesideMatch >= 0 && dimBesideMatch <= dimOverWhite + 7 && maximumRed(CGRectInset(matchRectInView, 1, 1)) >= 250;
        }

        int holeEdgeRampWidth(CGRect matchRectInView) const
        {
            auto [start, y] { devicePixel(CGPointMake(CGRectGetMinX(matchRectInView) - 8, CGRectGetMidY(matchRectInView))) };
            long end { std::min(start + std::lround(12 * m_scale), width()) };
            std::optional<long> lastDimmedPixel;
            for (long x = std::max(start, 0l); x < end; ++x) {
                int value { redAtDevicePixel(x, y) };
                if (value <= dimOverWhite + 2)
                    lastDimmedPixel = x;
                else if (value >= 250)
                    return lastDimmedPixel ? static_cast<int>(x - *lastDimmedPixel - 1) : -1;
            }
            return -1;
        }

    private:
        std::pair<long, long> devicePixel(CGPoint pointInView) const
        {
            NSPoint pointInWindow { [m_webView convertPoint:pointInView toView:nil] };
            return { std::lround(pointInWindow.x * m_scale), std::lround((m_windowHeight - pointInWindow.y) * m_scale) };
        }

        RGB colorAtDevicePixel(long x, long y) const
        {
            if (!m_reader || x < 0 || y < 0 || x >= width() || y >= height())
                return { -1, -1, -1 };
            auto srgb { m_reader->at(static_cast<unsigned>(x), static_cast<unsigned>(y)).tryGetAsSRGBABytes() };
            if (!srgb)
                return { -1, -1, -1 };
            auto resolvedColor { srgb->resolved() };
            return { resolvedColor.red, resolvedColor.green, resolvedColor.blue };
        }

        int redAtDevicePixel(long x, long y) const { return colorAtDevicePixel(x, y)[0]; }

        long width() const { return m_reader ? static_cast<long>(m_reader->width()) : 0; }
        long height() const { return m_reader ? static_cast<long>(m_reader->height()) : 0; }

        TestWKWebView *m_webView;
        CGFloat m_scale;
        CGFloat m_windowHeight;
        std::unique_ptr<CGImagePixelReader> m_reader;
    };

    static constexpr auto safariFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowFindIndicator | _WKFindOptionsDetermineMatchIndex | _WKFindOptionsShowOverlay) };
    static constexpr auto overlayFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowOverlay) };
    static constexpr auto findOptionsWithoutOverlay { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowFindIndicator) };

    // The overlay fills with SRGBA(26, 26, 26, 64), which reads 255 - 229 * 64 / 255 in every channel over white, so on a white page the red channel stands for the whole pixel.
    static constexpr int dimOverWhite { 198 };
    static constexpr CGPoint mainDimPoint { 700, 100 };
    static constexpr CGPoint childDimPoint { 400, 350 };
    static constexpr auto matchStyle { "<style>body { margin: 0; background: white } p { position: absolute; margin: 0; font: 16px/20px monospace }</style>"_s };

    static int dimmed(int value)
    {
        return static_cast<int>(std::lround((value * 191 + 26 * 64) / 255.));
    }

    enum class WithInternals : bool { No, Yes };
    static RetainPtr<WKWebViewConfiguration> configurationWithFindOverlayInUIProcess(bool enabled, WithInternals withInternals = WithInternals::No)
    {
        RetainPtr configuration { withInternals == WithInternals::Yes ? retainPtr([WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES]) : adoptNS([WKWebViewConfiguration new]) };
        setFeatureEnabled(configuration.get(), @"FindOverlayInUIProcessEnabled", enabled);
        return configuration;
    }

    static FrameSpec mainAndChildFrame(const String& mainText, const String& childText)
    {
        auto body { [](const String& text) {
            return makeString(matchStyle, "<p style='left: 20px; top: 20px'>"_s, text, "</p><p style='left: 20px; top: 60px'>"_s, text, "</p>"_s);
        } };
        return {
            .body = body(mainText),
            .children = { {
                .host = "b.com"_s,
                .body = body(childText),
                .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
            } },
        };
    }

    static FrameSpec mainAndChildFrameWithOneChildMatch()
    {
        auto root { mainAndChildFrame("hello"_s, "hello"_s) };
        root.children[0].body = makeString(matchStyle, "<p style='left: 20px; top: 20px'>hello</p>"_s);
        return root;
    }

    static FrameSpec mainAndDisplayNoneChildFrame(const String& mainText, const String& childText)
    {
        auto root { mainAndChildFrame(mainText, childText) };
        root.children[0].iframeAttributes = "style='display: none; position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s;
        return root;
    }

    static HTTPServer::ResponseMap htmlResources(Vector<std::pair<String, String>>&& pathsAndMarkup)
    {
        HTTPServer::ResponseMap resources;
        for (auto& [path, markup] : pathsAndMarkup)
            resources.add(path, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, makeString("<!DOCTYPE html>"_s, markup) });
        return resources;
    }

    static RetainPtr<WKFrameInfo> frameInfo(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        RetainPtr<_WKFrameTreeNode> node { [webView mainFrame] };
        for (auto index : path)
            node = [node childFrames][index];
        return [node info];
    }

    static pid_t processIdentifier(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        return [frameInfo(webView, path) _processIdentifier];
    }

    static bool hasOwnProcess(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        return processIdentifier(webView, path) != processIdentifier(webView, { });
    }

    static CGPoint contentOriginInView(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        CGPoint origin { CGPointZero };
        for (size_t depth = 0; depth < path.size(); ++depth) {
            NSString *script { [NSString stringWithFormat:@"(() => {"
                "    const iframe = document.querySelectorAll('iframe')[%u];"
                "    const rect = iframe.getBoundingClientRect();"
                "    const style = getComputedStyle(iframe);"
                "    return [rect.left + parseFloat(style.borderLeftWidth) + parseFloat(style.paddingLeft), rect.top + parseFloat(style.borderTopWidth) + parseFloat(style.paddingTop)];"
                "})()", path[depth]] };
            NSArray<NSNumber *> *contentOrigin { [webView objectByEvaluatingJavaScript:script inFrame:frameInfo(webView, Vector<unsigned> { path.span().first(depth) }).get()] };
            origin.x += contentOrigin[0].doubleValue;
            origin.y += contentOrigin[1].doubleValue;
        }
        return origin;
    }

    static CGRect textRectInView(TestWKWebView *webView, const Vector<unsigned>& path, NSString *text, unsigned occurrence)
    {
        NSString *script { [NSString stringWithFormat:@"(() => {"
            "    let occurrence = %u;"
            "    const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);"
            "    while (walker.nextNode()) {"
            "        const data = walker.currentNode.data;"
            "        for (let offset = data.indexOf('%@'); offset >= 0; offset = data.indexOf('%@', offset + 1)) {"
            "            if (occurrence--)"
            "                continue;"
            "            const range = document.createRange();"
            "            range.setStart(walker.currentNode, offset);"
            "            range.setEnd(walker.currentNode, offset + %lu);"
            "            const rect = range.getBoundingClientRect();"
            "            return [rect.left, rect.top, rect.width, rect.height];"
            "        }"
            "    }"
            "    return [0, 0, 0, 0];"
            "})()", occurrence, text, text, static_cast<unsigned long>(text.length)] };
        NSArray<NSNumber *> *rect { [webView objectByEvaluatingJavaScript:script inFrame:frameInfo(webView, path).get()] };
        CGPoint origin { contentOriginInView(webView, path) };
        return CGRectMake(origin.x + rect[0].doubleValue, origin.y + rect[1].doubleValue, rect[2].doubleValue, rect[3].doubleValue);
    }

    static CGRect scaledRect(CGRect rect, CGFloat scale)
    {
        return CGRectMake(CGRectGetMinX(rect) * scale, CGRectGetMinY(rect) * scale, CGRectGetWidth(rect) * scale, CGRectGetHeight(rect) * scale);
    }

    static bool waitUntil(MonotonicTime deadline, NOESCAPE const Function<bool()>& predicate)
    {
        do {
            if (predicate())
                return true;
            Util::runFor(0.1_s);
        } while (MonotonicTime::now() < deadline);
        return false;
    }

    static bool isTransparentAtCenter(CGImageRef image)
    {
        RetainPtr center { adoptCF(CGImageCreateWithImageInRect(image, CGRectMake(CGImageGetWidth(image) / 2, CGImageGetHeight(image) / 2, 1, 1))) };
        return CGImagePixelReader { center.get() }.isTransparentBlack(0, 0);
    }

    static RetainPtr<CGImageRef> windowSnapshot(TestWKWebView *webView, WaitsForWindowRendering waitsForWindowRendering = WaitsForWindowRendering::Yes, MonotonicTime deadline = MonotonicTime::now() + captureTimeout)
    {
        NSWindow *window { [webView window] };
        CGFloat scale { [window backingScaleFactor] };
        RetainPtr<CGImageRef> image;
        // The first capture of a new window can be larger than the window, and an undrawn window is transparent.
        bool didCapture { waitUntil(deadline, [&] {
            if (waitsForWindowRendering == WaitsForWindowRendering::Yes)
                [webView waitForWindowRendering];
            RetainPtr snapshot { adoptNS([webView _windowSnapshotInRect:CGRectNull withOptions:kCGWindowImageBoundsIgnoreFraming]) };
            image = [snapshot CGImageForProposedRect:nil context:nil hints:nil];
            return image
                && CGImageGetWidth(image.get()) == static_cast<size_t>(NSWidth([window frame]) * scale)
                && CGImageGetHeight(image.get()) == static_cast<size_t>(NSHeight([window frame]) * scale)
                && !isTransparentAtCenter(image.get());
        }) };
        return didCapture ? image : nullptr;
    }

    static Vector<int> windowRedValues(TestWKWebView *webView, const Vector<CGPoint>& pointsInView, WaitsForWindowRendering waitsForWindowRendering = WaitsForWindowRendering::Yes)
    {
        WindowCapture capture { webView, waitsForWindowRendering };
        if (!capture)
            return { };
        return WTF::map(pointsInView, [&](CGPoint pointInView) {
            return capture.red(pointInView);
        });
    }

    static Vector<RGB> stableColors(TestWKWebView *webView, const Vector<CGPoint>& pointsInView)
    {
        return stableColors(webView, pointsInView, [](auto&) {
            return true;
        });
    }

    static Vector<RGB> stableColors(TestWKWebView *webView, const Vector<CGPoint>& pointsInView, NOESCAPE const Function<bool(const WindowCapture&)>& showsExpectedState)
    {
        Vector<RGB> colors;
        Vector<RGB> previousColors;
        auto deadline { MonotonicTime::now() + 10_s };
        EXPECT_TRUE(waitUntil(deadline, [&] {
            WindowCapture capture { webView, WaitsForWindowRendering::Yes, deadline };
            if (!capture || !showsExpectedState(capture)) {
                colors = { };
                return false;
            }
            previousColors = std::exchange(colors, WTF::map(pointsInView, [&](CGPoint pointInView) {
                return capture.color(pointInView);
            }));
            return colors == previousColors;
        }));
        return colors;
    }

    static Vector<int> stableRedValues(TestWKWebView *webView, const Vector<CGPoint>& pointsInView)
    {
        return WTF::map(stableColors(webView, pointsInView), [](const RGB& color) {
            return color[0];
        });
    }

    static Vector<RGB> stableDevicePixelColors(TestWKWebView *webView, CGRect rectInView, NOESCAPE const Function<bool(const WindowCapture&)>& showsExpectedState)
    {
        Vector<RGB> colors;
        Vector<RGB> previousColors;
        auto deadline { MonotonicTime::now() + 10_s };
        EXPECT_TRUE(waitUntil(deadline, [&] {
            WindowCapture capture { webView, WaitsForWindowRendering::Yes, deadline };
            if (!capture || !showsExpectedState(capture)) {
                colors = { };
                return false;
            }
            previousColors = std::exchange(colors, capture.devicePixelColors(rectInView));
            return colors == previousColors;
        }));
        return colors;
    }

    static bool waitForFindCallbacks(FindOverlayFindDelegate *findDelegate, NSUInteger count)
    {
        return Util::waitFor([&] {
            return [findDelegate callbackCount] >= count;
        });
    }

    static bool waitForFindOverlayLayer(TestWKWebView *webView, NOESCAPE const Function<bool(const FindOverlayLayerState&)>& predicate)
    {
        return Util::waitFor([&] {
            auto layers { findOverlayLayerStates(webView) };
            return layers.size() == 1 && predicate(layers[0]);
        });
    }

    static bool isShownAfterFadingIn(const FindOverlayLayerState& layer)
    {
        // Window captures can lag the presentation layer, so also require that the finished fade is removed.
        return layer.isLastSublayerOfMainFrameContentRoot && layer.opacity == 1 && layer.presentationOpacity >= 0.999 && !layer.opacityAnimation;
    }

    static void expectPageDimmed(TestWKWebView *webView)
    {
        // A busy window server can show one frame of the fade-in twice, so wait until both points are dimmed.
        Vector<int> values;
        stableColors(webView, { mainDimPoint, childDimPoint }, [&](auto& capture) {
            values = { capture.red(mainDimPoint), capture.red(childDimPoint) };
            return std::abs(values[0] - dimOverWhite) <= 2 && std::abs(values[1] - dimOverWhite) <= 4;
        });
        ASSERT_EQ(values.size(), 2u);
        EXPECT_NEAR(values[0], dimOverWhite, 2);
        EXPECT_NEAR(values[1], dimOverWhite, 4);
    }

    static void expectPageUndimmed(TestWKWebView *webView)
    {
        Vector<int> values;
        stableColors(webView, { mainDimPoint, childDimPoint }, [&](auto& capture) {
            values = { capture.red(mainDimPoint), capture.red(childDimPoint) };
            return values[0] == 255 && values[1] == 255;
        });
        ASSERT_EQ(values.size(), 2u);
        EXPECT_EQ(values[0], 255);
        EXPECT_EQ(values[1], 255);
    }

    void loadPage(const FrameSpec& root, RetainPtr<WKWebViewConfiguration> configuration = configurationWithFindOverlayInUIProcess(true), HTTPServer::ResponseMap&& resources = { })
    {
        m_page.emplace(root, GetParam(), WTF::move(configuration), WTF::move(resources));
        webView = m_page->webView();
        findDelegate = adoptNS([FindOverlayFindDelegate new]);
        [webView _setFindDelegate:findDelegate.get()];
    }

    std::optional<FindTestPage> m_page;
    TestWKWebView *webView { nullptr };
    RetainPtr<FindOverlayFindDelegate> findDelegate;

    struct OverlayStatistics {
        uint64_t tileLayers { 0 };
        uint64_t paintedTiles { 0 };
        uint64_t dimLayers { 0 };
        uint64_t rootPlanes { 0 };
        uint64_t backingBytes { 0 };
        uint64_t rasterCount { 0 };
        uint64_t mappingPasses { 0 };
        uint64_t skippedUpdates { 0 };
        uint64_t layerQueriesUnderLock { 0 };
        double rasterScale { 0 };
        uint64_t rootPlaneRasterCount { 0 };
        uint64_t contentsUpdates { 0 };
        uint64_t planePromotions { 0 };
        uint64_t planeDemotions { 0 };
        uint64_t incomingMainPlanes { 0 };
        uint64_t droppedRasterResults { 0 };
        uint64_t heldRasterResults { 0 };
        uint64_t receivedFindOverlayDataCount { 0 };

        uint64_t updatesUnderLock() const { return mappingPasses + skippedUpdates; }
        uint64_t mainPlaneRasterCount() const { return rasterCount - rootPlaneRasterCount; }
    };

    static OverlayStatistics findOverlayStatistics(TestWKWebView *webView, std::optional<uint64_t> receivedCountRootFrameID = std::nullopt)
    {
        auto result { Box<RetainPtr<NSDictionary<NSString *, NSNumber *>>>::create() };
        auto receivedCount { Box<uint64_t>::create(0) };
        [webView _findOverlayStatisticsForTesting:makeBlockPtr([result, receivedCount, webView = RetainPtr { webView }, receivedCountRootFrameID](NSDictionary<NSString *, NSNumber *> *statistics) {
            if (receivedCountRootFrameID)
                *receivedCount = receivedFindOverlayDataCount(webView.get(), *receivedCountRootFrameID);
            *result = statistics;
        }).get()];
        EXPECT_TRUE(Util::waitFor([&] {
            return !!*result;
        }));
        NSDictionary<NSString *, NSNumber *> *statistics { result->get() };
        auto count { [statistics](NSString *key) {
            return static_cast<uint64_t>([statistics[key] unsignedLongLongValue]);
        } };
        return {
            .tileLayers = count(@"tileLayers"),
            .paintedTiles = count(@"paintedTiles"),
            .dimLayers = count(@"dimLayers"),
            .rootPlanes = count(@"rootPlanes"),
            .backingBytes = count(@"backingBytes"),
            .rasterCount = count(@"rasterCount"),
            .mappingPasses = count(@"mappingPasses"),
            .skippedUpdates = count(@"skippedUpdates"),
            .layerQueriesUnderLock = count(@"layerQueriesUnderLock"),
            .rasterScale = [statistics[@"rasterScale"] doubleValue],
            .rootPlaneRasterCount = count(@"rootPlaneRasterCount"),
            .contentsUpdates = count(@"contentsUpdates"),
            .planePromotions = count(@"planePromotions"),
            .planeDemotions = count(@"planeDemotions"),
            .incomingMainPlanes = count(@"incomingMainPlanes"),
            .droppedRasterResults = count(@"droppedRasterResults"),
            .heldRasterResults = count(@"heldRasterResults"),
            .receivedFindOverlayDataCount = *receivedCount,
        };
    }

    static OverlayStatistics waitForFindOverlayStatistics(TestWKWebView *webView, NOESCAPE const Function<bool(const OverlayStatistics&)>& predicate)
    {
        OverlayStatistics statistics;
        EXPECT_TRUE(Util::waitFor([&] {
            statistics = findOverlayStatistics(webView);
            return predicate(statistics);
        }));
        return statistics;
    }

    static constexpr auto selfScrollingScript { "<script>"
        "window.scrollStepCount = 0;"
        "window.isScrolling = false;"
        "function scrollStep() {"
        "    if (!window.isScrolling)"
        "        return;"
        "    document.scrollingElement.scrollTop += 2;"
        "    ++window.scrollStepCount;"
        "    requestAnimationFrame(scrollStep);"
        "}"
        "function startScrolling() {"
        "    window.isScrolling = true;"
        "    requestAnimationFrame(scrollStep);"
        "}"
        "function stopScrolling() {"
        "    window.isScrolling = false;"
        "}"
        "</script>"_s };

    static void startSelfScrolling(TestWKWebView *webView, WKFrameInfo *frame)
    {
        [webView objectByEvaluatingJavaScript:@"startScrolling(); true" inFrame:frame];
    }

    static void stopSelfScrolling(TestWKWebView *webView, WKFrameInfo *frame)
    {
        [webView objectByEvaluatingJavaScript:@"stopScrolling(); true" inFrame:frame];
    }

    static unsigned selfScrollStepCount(TestWKWebView *webView, WKFrameInfo *frame)
    {
        return [[webView objectByEvaluatingJavaScript:@"window.scrollStepCount" inFrame:frame] unsignedIntValue];
    }

    static NSUInteger findOverlayPlaneLayerCount(TestWKWebView *webView)
    {
        @autoreleasepool {
            RetainPtr containerLayer { findOverlayContainerLayer(webView) };
            NSUInteger count { 0 };
            for (CALayer *sublayer in [containerLayer sublayers]) {
                if ([sublayer.name isEqualToString:@"Find overlay plane"])
                    ++count;
            }
            return count;
        }
    }

    static OverlayStatistics settledFindOverlayStatistics(TestWKWebView *webView)
    {
        EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
        [webView waitForNextPresentationUpdate];
        return findOverlayStatistics(webView);
    }

    static uint64_t findOverlayBudgetBytes(TestWKWebView *webView, CGFloat deviceScale)
    {
        return static_cast<uint64_t>(2 * CGRectGetWidth([webView bounds]) * CGRectGetHeight([webView bounds]) * deviceScale * deviceScale * 4);
    }

    static CGFloat tileSizeInDocument(CGFloat deviceScale, CGFloat pageScale)
    {
        return 512 / (deviceScale * pageScale);
    }

    static unsigned tileCount(CGRect rect, CGFloat tileSize)
    {
        auto tileIndex { [tileSize](CGFloat coordinate) {
            return static_cast<long>(std::floor(coordinate / tileSize));
        } };
        long columns { tileIndex(CGRectGetMaxX(rect) - 0.001) - tileIndex(CGRectGetMinX(rect)) + 1 };
        long rows { tileIndex(CGRectGetMaxY(rect) - 0.001) - tileIndex(CGRectGetMinY(rect)) + 1 };
        return static_cast<unsigned>(std::max(columns, 0l) * std::max(rows, 0l));
    }

    static constexpr CGFloat holeDecorationOutset { 4 };

    static constexpr NSUInteger everyMatch { 20000 };

    struct MatchGrid {
        CGPoint origin { 8, 8 };
        unsigned columns { 0 };
        unsigned rows { 0 };
        CGSize cellSize { 12, 14.5 };
        ASCIILiteral font { "5px Menlo"_s };
        ASCIILiteral token { "q"_s };
        unsigned columnStep { 1 };
        unsigned rowStep { 1 };
        String skipCell { "false"_s };
    };

    static String matchGridMarkup(const MatchGrid& grid)
    {
        return makeString("<div style='position: absolute; left: "_s, grid.origin.x, "px; top: "_s, grid.origin.y, "px; display: grid; grid-template-columns: repeat("_s, grid.columns, ", "_s, grid.cellSize.width, "px); grid-auto-rows: "_s, grid.cellSize.height, "px; font: "_s, grid.font, "; line-height: "_s, grid.cellSize.height, "px; white-space: pre'></div><script>(() => {"
            "    const grid = document.currentScript.previousElementSibling;"
            "    for (let row = 0; row < "_s, grid.rows, "; ++row) {"
            "        for (let column = 0; column < "_s, grid.columns, "; ++column) {"
            "            const x = "_s, grid.origin.x, " + column * "_s, grid.cellSize.width, ";"
            "            const y = "_s, grid.origin.y, " + row * "_s, grid.cellSize.height, ";"
            "            const keep = !(row % "_s, grid.rowStep, ") && !(column % "_s, grid.columnStep, ") && !("_s, grid.skipCell, ");"
            "            grid.appendChild(document.createElement('span')).textContent = keep ? '"_s, grid.token, "' : '';"
            "        }"
            "    }"
            "})()</script>"_s);
    }

    static String gridPageMarkup(std::initializer_list<MatchGrid> grids, const String& otherMarkup = { })
    {
        StringBuilder markup;
        markup.append("<style>body { margin: 0; background: white } p { position: absolute; margin: 0; font: 16px/20px Menlo }</style>"_s, otherMarkup);
        for (auto& grid : grids)
            markup.append(matchGridMarkup(grid));
        return markup.toString();
    }

    static void expectIsolatedGridMatches(TestWKWebView *webView, const Vector<unsigned>& path, unsigned columns)
    {
        CGRect firstMatchRect { textRectInView(webView, path, @"q", 0) };
        CGRect nextMatchRect { textRectInView(webView, path, @"q", 1) };
        CGRect nextRowMatchRect { textRectInView(webView, path, @"q", columns) };
        EXPECT_GT(CGRectGetMinX(nextMatchRect) - CGRectGetMaxX(firstMatchRect), 2 * holeDecorationOutset);
        EXPECT_GT(CGRectGetMinY(nextRowMatchRect) - CGRectGetMaxY(firstMatchRect), 2 * holeDecorationOutset);
    }

    static void magnify(TestWKWebView *webView, NSEventPhase phase, CGFloat delta)
    {
        static NSInteger eventNumber { 0 };
        NSPoint locationInWindow { NSMidX([webView frame]), NSMidY([webView frame]) };
        RetainPtr window { [webView hostWindow] };
        NSPoint globalLocation { [window convertRectToScreen:NSMakeRect(locationInWindow.x, locationInWindow.y, 1, 1)].origin };
        RetainPtr event { adoptNS([[SyntheticNSEvent alloc] initMagnifyEventAtLocation:locationInWindow globalLocation:globalLocation magnification:delta phase:phase time:NSProcessInfo.processInfo.systemUptime eventNumber:++eventNumber window:window.get()]) };
        dispatchSyntheticEvent(event.get(), webView, @"magnify", ^(NSView *targetView, NSEvent *syntheticEvent) {
            [targetView magnifyWithEvent:syntheticEvent];
        });
        [webView waitForNextPresentationUpdate];
    }

    static void setMagnification(TestWKWebView *webView, CGFloat magnification)
    {
        [webView setAllowsMagnification:YES];
        [webView setMagnification:magnification centeredAtPoint:CGPointZero];
        [webView waitForNextPresentationUpdate];
        [webView waitForNextPresentationUpdate];
        EXPECT_EQ([webView magnification], magnification);
    }

    static Vector<CGFloat> distinctTileContentsScales(const FindOverlayLayerState& layer)
    {
        Vector<CGFloat> scales;
        for (auto scale : layer.tileContentsScales) {
            if (!scales.contains(scale))
                scales.append(scale);
        }
        return scales;
    }

    struct PainterCaptureOptions {
        CGFloat deviceScale { 2 };
        CGFloat magnification { 1 };
        CGFloat scrollY { 0 };
        CGPoint dimPoint { mainDimPoint };
        bool acceleratedDrawing { true };
    };

    struct PainterCapture {
        Vector<RGB> colors;
        long width { 0 }; // In device pixels.
    };

    static constexpr int maximumRasterizerDifference { 32 };
    static constexpr size_t maximumRasterizerDifferingPerMille { 30 };

    PainterCapture capturePainter(const FrameSpec& root, bool findOverlayInUIProcess, NSString *string, CGRect rectInView, const PainterCaptureOptions& options) const
    {
        RetainPtr configuration { findOverlayConfiguration(findOverlayInUIProcess) };
        if (!options.acceleratedDrawing)
            [[configuration preferences] _setAcceleratedDrawingEnabled:NO];
        // With site isolation, the UI process draws the overlay even with FindOverlayInUIProcessEnabled off.
        FindTestPage page { root, findOverlayInUIProcess ? GetParam() : SiteIsolation::Off, configuration };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        [webView _setOverrideDeviceScaleFactor:options.deviceScale];
        [webView waitForNextPresentationUpdate];
        if (options.magnification != 1)
            setMagnification(webView, options.magnification);

        [webView _findString:string options:overlayFindOptions maxCount:everyMatch];
        if (!waitForFindCallbacks(findDelegate.get(), 1))
            return { };
        if (findOverlayInUIProcess)
            EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
        if (options.scrollY) {
            [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"scrollTo(0, %f); true", options.scrollY]];
            [webView waitForNextPresentationUpdate];
        }
        auto colors { stableDevicePixelColors(webView, rectInView, [&](auto& capture) {
            int dimValue { capture.red(options.dimPoint) };
            return dimValue >= dimOverWhite - 4 && dimValue <= dimOverWhite + 4;
        }) };
        return { WTF::move(colors), std::lround(CGRectGetWidth(rectInView) * [[webView window] backingScaleFactor]) };
    }

    // With accelerated drawing the web process draws ring edges slightly differently from the UI process's CPU drawing.
    void expectPaintersMatch(const FrameSpec& root, NSString *string, CGRect rectInView, int tolerance, PainterCaptureOptions options, std::initializer_list<bool> acceleratedDrawingModes = { false, true }) const
    {
        for (bool acceleratedDrawing : acceleratedDrawingModes) {
            SCOPED_TRACE(acceleratedDrawing ? "with accelerated drawing" : "without accelerated drawing");
            options.acceleratedDrawing = acceleratedDrawing;
            auto webProcessCapture { capturePainter(root, false, string, rectInView, options) };
            auto uiProcessCapture { capturePainter(root, true, string, rectInView, options) };
            auto& webProcessColors { webProcessCapture.colors };
            auto& uiProcessColors { uiProcessCapture.colors };
            ASSERT_FALSE(webProcessColors.isEmpty());
            ASSERT_EQ(webProcessColors.size(), uiProcessColors.size());

            long width { webProcessCapture.width };
            size_t differingPixelCount { 0 };
            int largestDifference { 0 };
            size_t largestDifferenceIndex { 0 };
            for (size_t i = 0; i < webProcessColors.size(); ++i) {
                int difference { 0 };
                for (size_t channel = 0; channel < 3; ++channel)
                    difference = std::max(difference, std::abs(webProcessColors[i][channel] - uiProcessColors[i][channel]));
                if (difference > tolerance)
                    ++differingPixelCount;
                if (difference > largestDifference) {
                    largestDifference = difference;
                    largestDifferenceIndex = i;
                }
            }
            ::testing::Message description;
            description << differingPixelCount << " of " << webProcessColors.size() << " device pixels differ by more than " << tolerance << "; the largest difference is " << largestDifference
                << " at device pixel (" << (width ? largestDifferenceIndex % width : 0) << ", " << (width ? largestDifferenceIndex / width : 0) << ") of the rect, where the web process draws "
                << webProcessColors[largestDifferenceIndex][0] << " and the UI process " << uiProcessColors[largestDifferenceIndex][0];
            if (!acceleratedDrawing) {
                EXPECT_LE(largestDifference, tolerance) << description;
                continue;
            }
            EXPECT_LE(largestDifference, maximumRasterizerDifference) << description;
            EXPECT_LE(differingPixelCount * 1000, webProcessColors.size() * maximumRasterizerDifferingPerMille) << description;
        }
    }

    static bool waitForFindOverlayToFadeIn(TestWKWebView *webView)
    {
        return waitForFindOverlayLayer(webView, isShownAfterFadingIn);
    }

    static uint64_t findMatchRectsGeneration(TestWKWebView *webView)
    {
        uint64_t generation { 0 };
        for (NSDictionary *entry in [[webView _findMatchRectsByFrameForTesting] allValues])
            generation += [entry[@"generation"] unsignedLongLongValue];
        return generation;
    }

    static void waitForRenderingUpdateInMainFrame(TestWKWebView *webView)
    {
        [webView objectByCallingAsyncFunction:@"await new Promise(resolve => requestAnimationFrame(() => setTimeout(resolve)))" withArguments:nil];
    }

    struct OpacitySample {
        CFTimeInterval time { 0 };
        size_t layerCount { 0 };
        float opacity { 0 };
        float presentationOpacity { 0 };
        std::optional<FindOverlayLayerState::OpacityAnimation> opacityAnimation;
    };

    // Flush so that the presentation layer has the changes of this run loop turn.
    static OpacitySample findOverlayOpacitySample(TestWKWebView *webView)
    {
        @autoreleasepool {
            [CATransaction flush];
            auto layers { findOverlayLayerStates(webView) };
            OpacitySample sample { .time = CACurrentMediaTime(), .layerCount = layers.size() };
            if (layers.size() != 1)
                return sample;
            sample.opacity = layers[0].opacity;
            sample.presentationOpacity = layers[0].presentationOpacity;
            sample.opacityAnimation = layers[0].opacityAnimation;
            return sample;
        }
    }

    static bool sampleFindOverlayOpacityUntil(TestWKWebView *webView, Vector<OpacitySample>& samples, NOESCAPE const Function<bool(const OpacitySample&)>& predicate)
    {
        auto deadline { MonotonicTime::now() + 10_s };
        do {
            samples.append(findOverlayOpacitySample(webView));
            if (predicate(samples.last()))
                return true;
            [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.001]];
        } while (MonotonicTime::now() < deadline);
        return false;
    }

    static bool isFadingOut(const OpacitySample& sample)
    {
        return sample.layerCount == 1 && !sample.opacity && sample.opacityAnimation && !sample.opacityAnimation->toValue;
    }

    static bool hasFadedOut(const OpacitySample& sample)
    {
        return !sample.layerCount || (sample.layerCount == 1 && !sample.opacity && !sample.presentationOpacity && !sample.opacityAnimation);
    }

    static bool hasFadedIn(const OpacitySample& sample)
    {
        return sample.layerCount == 1 && sample.opacity == 1 && sample.presentationOpacity >= 0.999;
    }

    static bool isShownWithoutFade(const OpacitySample& sample)
    {
        return sample.layerCount == 1 && sample.opacity == 1 && sample.presentationOpacity == 1 && !sample.opacityAnimation;
    }

    static void expectFindOverlayFade(const FindOverlayLayerState::OpacityAnimation& animation, float toValue)
    {
        EXPECT_EQ(animation.toValue, toValue);
        EXPECT_EQ(animation.duration, fadeDuration);
        EXPECT_EQ(animation.timingFunctionControlPoints, timingFunctionControlPoints([CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut]));
    }

    static void expectSingleFadeOut(const Vector<OpacitySample>& samples)
    {
        auto fadeOutStart { std::ranges::find_if(samples, isFadingOut) };
        ASSERT_NE(fadeOutStart, samples.end()) << "no fade-out in " << samples.size() << " samples; the last has opacity " << (samples.isEmpty() ? -1.f : samples.last().opacity);
        expectFindOverlayFade(*fadeOutStart->opacityAnimation, 0);
        EXPECT_TRUE(std::all_of(samples.begin(), fadeOutStart, [](auto& sample) {
            return sample.layerCount == 1;
        }));

        std::optional<size_t> firstIncrease;
        bool hasLeftLayerTree { false };
        for (auto sample { fadeOutStart + 1 }; sample < samples.end() && !firstIncrease; ++sample) {
            if (!sample->layerCount) {
                hasLeftLayerTree = true;
                continue;
            }
            if (hasLeftLayerTree || sample->layerCount != 1 || sample->opacity || (!hasFadedOut(*(sample - 1)) && sample->presentationOpacity > (sample - 1)->presentationOpacity + 0.01))
                firstIncrease = static_cast<size_t>(sample - samples.begin());
        }
        EXPECT_FALSE(firstIncrease) << "the overlay goes back up at sample " << firstIncrease.value_or(0) << " of " << samples.size();
        EXPECT_TRUE(hasFadedOut(samples.last()));
    }

    static std::optional<CGRect> selectionRectInView(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        NSArray<NSNumber *> *rect { [webView objectByEvaluatingJavaScript:@"(() => {"
            "    const selection = getSelection();"
            "    if (!selection.rangeCount || selection.isCollapsed)"
            "        return [];"
            "    const rect = selection.getRangeAt(0).getBoundingClientRect();"
            "    return [rect.left, rect.top, rect.width, rect.height];"
            "})()" inFrame:frameInfo(webView, path).get()] };
        if (rect.count != 4)
            return std::nullopt;
        CGPoint origin { contentOriginInView(webView, path) };
        return CGRectMake(origin.x + rect[0].doubleValue, origin.y + rect[1].doubleValue, rect[2].doubleValue, rect[3].doubleValue);
    }

    // The selection highlight fills the hole at a selected match.
    static Vector<CGRect> unselectedMatchRects(TestWKWebView *webView, NSString *text, const Vector<Vector<unsigned>>& paths)
    {
        auto selectionRects { WTF::map(paths, [&](auto& path) {
            return selectionRectInView(webView, path);
        }) };
        Vector<CGRect> rects;
        for (auto& path : paths) {
            for (unsigned occurrence = 0; occurrence < 2; ++occurrence) {
                CGRect rect { textRectInView(webView, path, text, occurrence) };
                if (CGRectIsEmpty(rect))
                    continue;
                if (std::ranges::none_of(selectionRects, [&](auto& selectionRect) { return selectionRect && CGRectIntersectsRect(*selectionRect, rect); }))
                    rects.append(rect);
            }
        }
        return rects;
    }

    static bool showsHoles(TestWKWebView *webView, const Vector<CGRect>& matchRects)
    {
        WindowCapture capture { webView };
        return std::ranges::all_of(matchRects, [&](auto& rect) {
            return capture.showsHole(rect);
        });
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

    static RetainPtr<NSHashTable<CALayer *>> findOverlayLayersHeldWeakly(TestWKWebView *webView)
    {
        RetainPtr layers { [NSHashTable<CALayer *> weakObjectsHashTable] };
        @autoreleasepool {
            if (Class overlayClass = NSClassFromString(@"WKFindOverlayLayer"))
                addFindOverlayLayers(webView.layer, overlayClass, layers.get());
        }
        return layers;
    }

    static NSUInteger liveLayerCount(NSHashTable<CALayer *> *layers)
    {
        @autoreleasepool {
            [CATransaction flush];
            return layers.allObjects.count;
        }
    }

    static RetainPtr<CALayer> findOverlayContainerLayer(TestWKWebView *webView)
    {
        RetainPtr layers { findOverlayLayersHeldWeakly(webView) };
        Class overlayClass { NSClassFromString(@"WKFindOverlayLayer") };
        for (CALayer *layer in [layers allObjects]) {
            if ([layer isKindOfClass:overlayClass])
                return layer;
        }
        return nullptr;
    }

    static Vector<RetainPtr<IOSurfaceRef>> paintedTileSurfaces(TestWKWebView *webView)
    {
        Vector<RetainPtr<IOSurfaceRef>> surfaces;
        @autoreleasepool {
            RetainPtr layers { findOverlayLayersHeldWeakly(webView) };
            for (CALayer *layer in [layers allObjects]) {
                id contents { layer.contents };
                if (![layer.name isEqualToString:@"Find overlay tile"] || !contents || CFGetTypeID(static_cast<CFTypeRef>(contents)) != IOSurfaceGetTypeID())
                    continue;
                RetainPtr surface { static_cast<IOSurfaceRef>(contents) };
                if (IOSurfaceGetWidth(surface.get()) > 1 && !surfaces.contains(surface))
                    surfaces.append(WTF::move(surface));
            }
        }
        return surfaces;
    }

    static size_t volatileSurfaceCount(const Vector<RetainPtr<IOSurfaceRef>>& surfaces)
    {
        size_t count { 0 };
        for (auto& surface : surfaces) {
            uint32_t state { kIOSurfacePurgeableNonVolatile };
            IOSurfaceSetPurgeable(surface.get(), kIOSurfacePurgeableKeepCurrent, &state);
            if (state != kIOSurfacePurgeableNonVolatile)
                ++count;
        }
        return count;
    }

    // Like an app's run loop between events, drain an autorelease pool after each run.
    static bool waitForSurfacesToBeReleased(const Vector<RetainPtr<IOSurfaceRef>>& surfaces)
    {
        for (unsigned tries = 0; tries < 100; ++tries) {
            @autoreleasepool {
                Util::runFor(0.1_s);
            }
            if (std::ranges::all_of(surfaces, [](auto& surface) { return CFGetRetainCount(surface.get()) == 1; }))
                return true;
        }
        return false;
    }

    static void pauseFindOverlayFade(CALayer *layer)
    {
        CFTimeInterval time { [layer convertTime:CACurrentMediaTime() fromLayer:nil] };
        layer.speed = 0;
        layer.timeOffset = time;
    }

    static void advancePausedFindOverlayFade(CALayer *layer, CFTimeInterval interval)
    {
        layer.timeOffset += interval;
    }

    static void resumeFindOverlayFade(CALayer *layer)
    {
        CFTimeInterval pausedTime { layer.timeOffset };
        layer.speed = 1;
        layer.timeOffset = 0;
        layer.beginTime = 0;
        layer.beginTime = [layer convertTime:CACurrentMediaTime() fromLayer:nil] - pausedTime;
    }

    static constexpr CFTimeInterval fadeDuration { WebCore::PageOverlay::fadeAnimationDuration().seconds() };

    RetainPtr<WKWebViewConfiguration> findOverlayConfiguration(bool findOverlayInUIProcess = true, WithInternals withInternals = WithInternals::No) const
    {
        RetainPtr configuration { configurationWithFindOverlayInUIProcess(findOverlayInUIProcess, withInternals) };
        setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", GetParam() == SiteIsolation::On);
        return configuration;
    }

    // With site isolation, the UI process draws the overlay even with FindOverlayInUIProcessEnabled off.
    Vector<bool> findOverlayInUIProcessValues() const
    {
        if (GetParam() == SiteIsolation::On)
            return { true };
        return { false, true };
    }

    static double scrollY(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        return [[webView objectByEvaluatingJavaScript:@"scrollY" inFrame:frameInfo(webView, path).get()] doubleValue];
    }

    static void expectNoFindOverlayAfterRenderingUpdate(TestWKWebView *webView)
    {
        [webView waitForNextPresentationUpdate];
        waitForRenderingUpdateInMainFrame(webView);
        EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
        expectPageUndimmed(webView);
    }

    static bool showsNoFindOverlay(TestWKWebView *webView)
    {
        return std::ranges::all_of(findOverlayLayerStates(webView), [](auto& layer) {
            return !layer.opacity && !layer.presentationOpacity && !layer.opacityAnimation;
        });
    }

    static String sortedRectsDescription(Vector<CGRect> rects)
    {
        std::ranges::sort(rects, [](auto& a, auto& b) {
            return std::tie(a.origin.y, a.origin.x, a.size.height, a.size.width) < std::tie(b.origin.y, b.origin.x, b.size.height, b.size.width);
        });
        StringBuilder description;
        for (auto& rect : rects)
            description.append('(', rect.origin.x, ", "_s, rect.origin.y, ", "_s, rect.size.width, ", "_s, rect.size.height, ") "_s);
        return description.toString();
    }

    static String findOverlayHoleRects(TestWKWebView *webView)
    {
        if (findOverlayLayerStates(webView).size() != 1)
            return { };
        Vector<CGRect> rects;
        for (NSValue *rect in [webView _findOverlayHoleRectsForTesting])
            rects.append(rect.rectValue);
        return sortedRectsDescription(WTF::move(rects));
    }

    static unsigned textMatchMarkerCount(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        return textMatchMarkerCountInFrame(webView, frameInfo(webView, path).get());
    }

    static NSArray<NSString *> *findQueryPrefixesWhileChildFrameIsStopped(TestWKWebView *webView, NOESCAPE const Function<void(bool childFrameIsStopped)>& beforeResumingChildFrame)
    {
        NSArray<NSString *> *queries { @[ @"h", @"he", @"hel", @"hell", @"hello" ] };
        std::optional<StoppedProcess> stoppedChild;
        if (hasOwnProcess(webView, { 0 }))
            stoppedChild.emplace(processIdentifier(webView, { 0 }));
        for (NSString *query in queries)
            [webView _findString:query options:safariFindOptions maxCount:1000];
        beforeResumingChildFrame(!!stoppedChild);
        return queries;
    }

    static FrameSpec withOtherChildFrame(FrameSpec root)
    {
        root.children.append({
            .host = "c.com"_s,
            .body = makeString(matchStyle, "<p style='left: 20px; top: 20px'>nothing</p>"_s),
            .iframeAttributes = "style='position: absolute; left: 550px; top: 150px; width: 200px; height: 200px; border: none'"_s,
        });
        return root;
    }

    // Reading the frame tree waits for every web process, so tests read frame identifiers before stopping a process.
    static uint64_t frameIdentifier(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        return [frameInfo(webView, path) _handle].frameID;
    }

    static bool hasRemoteChildOrigin(TestWKWebView *webView, uint64_t rootFrameID, uint64_t childFrameID, CGPoint origin)
    {
        NSValue *remoteChildOrigin { [webView _findMatchRectsByFrameForTesting][@(rootFrameID)][@"remoteChildOrigins"][@(childFrameID)] };
        return remoteChildOrigin && CGPointEqualToPoint(remoteChildOrigin.pointValue, origin);
    }

    static constexpr auto noTextFinderOptions { static_cast<NSTextFinderAsynchronousDocumentFindOptions>(0) };

    static NSUInteger textFinderMatchCount(TestWKWebView *webView, NSString *string, NSUInteger maxResults)
    {
        TextFinderTester find { webView };
        return [find.findMatches(string, noTextFinderOptions, maxResults).matches count];
    }

    static void findStringMatches(TestWKWebView *webView, NSString *string, WKFindOptions options)
    {
        WKPageFindStringMatches([webView _pageForTesting], Util::toWK(string.UTF8String).get(), options, 1000);
    }

    static constexpr WKFindOptions findStringMatchesOptions { kWKFindOptionsCaseInsensitive | kWKFindOptionsShowOverlay | kWKFindOptionsShowFindIndicator };

    static bool sampleFindOverlayOpacityUntilProcessesReply(TestWKWebView *webView, Vector<OpacitySample>& samples, const Vector<RetainPtr<WKFrameInfo>>& frames)
    {
        auto pendingReplyCount { Box<size_t>::create(frames.size()) };
        for (auto& frame : frames) {
            [webView evaluateJavaScript:@"true" inFrame:frame.get() completionHandler:makeBlockPtr([pendingReplyCount](id, NSError *) {
                --*pendingReplyCount;
            }).get()];
        }
        return sampleFindOverlayOpacityUntil(webView, samples, [&](auto&) {
            return !*pendingReplyCount;
        });
    }

    static bool sampleFindOverlayOpacityUntilNextPresentationUpdate(TestWKWebView *webView, Vector<OpacitySample>& samples)
    {
        auto didUpdate { Box<bool>::create(false) };
        [webView _doAfterNextPresentationUpdate:makeBlockPtr([didUpdate] {
            *didUpdate = true;
        }).get()];
        return sampleFindOverlayOpacityUntil(webView, samples, [&](auto&) {
            return *didUpdate;
        });
    }

    static NSUInteger findMatchRectCount(TestWKWebView *webView, WKFrameInfo *rootFrame)
    {
        return [[webView _findMatchRectsByFrameForTesting][@([rootFrame _handle].frameID)][@"rects"] count];
    }

    static NSUInteger receivedFindOverlayDataCount(TestWKWebView *webView, uint64_t rootFrameID)
    {
        return [[webView _receivedFindOverlayDataCountsByFrameForTesting][@(rootFrameID)] unsignedIntegerValue];
    }

    static NSUInteger receivedFindOverlayDataCount(TestWKWebView *webView, WKFrameInfo *rootFrame)
    {
        return receivedFindOverlayDataCount(webView, [rootFrame _handle].frameID);
    }

    static void pressMouseButton(TestWKWebView *webView, CGPoint pointInView, NSEventType eventType = NSEventTypeLeftMouseDown)
    {
        [webView mouseDownAtPoint:[webView convertPoint:pointInView toView:nil] simulatePressure:NO withFlags:0 eventType:eventType];
        [webView waitForPendingMouseEvents];
    }

    static void releaseMouseButton(TestWKWebView *webView, CGPoint pointInView, NSEventType eventType = NSEventTypeLeftMouseUp)
    {
        [webView mouseUpAtPoint:[webView convertPoint:pointInView toView:nil] withFlags:0 eventType:eventType];
        [webView waitForPendingMouseEvents];
    }

    static void click(TestWKWebView *webView, CGPoint pointInView)
    {
        pressMouseButton(webView, pointInView);
        releaseMouseButton(webView, pointInView);
    }

    static void countMouseEvents(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        [webView objectByEvaluatingJavaScript:@"window.mouseDownEventCount = 0;"
            "window.contextMenuEventCount = 0;"
            "addEventListener('mousedown', () => ++window.mouseDownEventCount);"
            "addEventListener('contextmenu', event => {"
            "    ++window.contextMenuEventCount;"
            "    event.preventDefault();"
            "});"
            "true" inFrame:frameInfo(webView, path).get()];
    }

    static int mouseDownEventCount(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        return [[webView objectByEvaluatingJavaScript:@"window.mouseDownEventCount" inFrame:frameInfo(webView, path).get()] intValue];
    }

    static int contextMenuEventCount(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        return [[webView objectByEvaluatingJavaScript:@"window.contextMenuEventCount" inFrame:frameInfo(webView, path).get()] intValue];
    }

    static bool hasStartedFadingOut(const OpacitySample& sample)
    {
        return isFadingOut(sample) || hasFadedOut(sample);
    }

    enum class SubpixelHolesRequest : uint8_t { FindWithMainFrameMatch, CountWithChildFrameMatchOnly, FindInGrandchildFrame };
    void checkSubpixelChildFrameHolesMatchWithoutSiteIsolation(SubpixelHolesRequest, CGFloat deviceScale, CGFloat magnification);

    enum class ScaleChange : bool { DeviceScale, Magnification };
    enum class Reversal : bool { DismissDuringFadeIn, FindDuringFadeOut };
    void checkReversalFadesFromCurrentOpacity(Reversal);
    void checkScrollBeforeNewScaleIsShownSwapsInNewScale(ScaleChange);
    void checkHolesAcrossTileSeamsMatchWebProcessPainter(CGFloat deviceScale, CGFloat magnification) const;
    void checkDensePaintUnitMatchesWebProcessPainter(CGFloat deviceScale, bool acceleratedDrawing) const;
    static String smallDocumentMarkup();
    void checkSmallDocumentUsesSinglePaintUnit(CGFloat deviceScale, CGFloat scrollPosition) const;
    void checkMovedHoleShowsOnceItsTilesArePainted(int matchLeft, size_t movedMatchTileCount);
    enum class DocumentOverlayInstallOrder : bool { BeforeFind, AfterFind };
    void checkDocumentOverlayIsNotDimmed(DocumentOverlayInstallOrder);
    enum class ElementSelectionPress : bool { MainFrame, ChildFrame };
    void checkMouseDownForElementSelectionKeepsOverlay(ElementSelectionPress);
};

INSTANTIATE_TEST_SUITE_P(FindInPage, FindOverlay, testing::Values(SiteIsolation::Off, SiteIsolation::On), [](auto& info) {
    return std::string { info.param == SiteIsolation::On ? "SiteIsolation" : "NoSiteIsolation" };
});

TEST_P(FindOverlay, SingleFrameDimsPageAndRingsMatches)
{
    // Rings are opaque white and holes show the white page. The shadow is black at half alpha, so it darkens the dim
    // next to each ring, and where a rounded corner leaves no ring, but by at most half.
    static constexpr std::array samples {
        PixelSample { "dim over white"_s, { 600, 100 }, Expected::Dim },
        PixelSample { "hole"_s, { 60, 205 }, Expected::White },
        PixelSample { "ring above the hole"_s, { 60, 200 }, Expected::White },
        PixelSample { "shadow above the hole"_s, { 60, 199 }, Expected::Shadow },
        PixelSample { "dim above the shadow"_s, { 60, 198 }, Expected::Dim },
        PixelSample { "ring left of the hole"_s, { 39, 206 }, Expected::White },
        PixelSample { "shadow left of the hole"_s, { 38, 206 }, Expected::Shadow },
        PixelSample { "dim left of the shadow"_s, { 37, 206 }, Expected::Dim },
        PixelSample { "rounded corner above the hole"_s, { 40, 200 }, Expected::Shadow },
        PixelSample { "rounded corner left of the hole"_s, { 39, 201 }, Expected::Shadow },
        PixelSample { "ring left of where the first and second lines of the cluster overlap"_s, { 199, 322 }, Expected::White },
        PixelSample { "ring left of where the second and third lines of the cluster overlap"_s, { 199, 343 }, Expected::White },
        PixelSample { "between the first and second lines of the cluster"_s, { 205, 322 }, Expected::White },
        PixelSample { "ring below the first line of the cluster"_s, { 300, 322 }, Expected::White },
        PixelSample { "shadow below the first line of the cluster"_s, { 300, 323 }, Expected::Shadow },
        PixelSample { "shadow in the concave corner of the cluster"_s, { 262, 323 }, Expected::Shadow },
        PixelSample { "shadow below the concave corner of the cluster"_s, { 261, 324 }, Expected::Shadow },
        PixelSample { "shadow right of the second line of the cluster"_s, { 261, 332 }, Expected::Shadow },
        PixelSample { "dim right of the second line of the cluster"_s, { 300, 332 }, Expected::Dim },
    };

    for (bool findOverlayInUIProcess : findOverlayInUIProcessValues()) {
        SCOPED_TRACE(findOverlayInUIProcess ? "find overlay in the UI process" : "find overlay in the web process");
        // Enough matches below the fold that painting every rect, not only those near the dirty rect, rounds the cluster differently.
        FindTestPage page { FindTestFixtures::singleFrame("<style>"
            "body { margin: 0; height: 3000px; background: white; }"
            "p { position: absolute; margin: 0; font: 20px/25px monospace; }"
            "</style>"
            "<p style='left: 40px; top: 40px'>hello</p>"
            "<p style='left: 40px; top: 200px'>hello</p>"
            "<p style='left: 200px; top: 300px; line-height: 21px'>hellohellohello<br>hello<br>hellohello</p>"
            "<p style='left: 40px; top: 2000px; width: 720px'>hello hello hello hello hello hello hello hello hello hello hello hello "
            "hello hello hello hello hello hello hello hello hello hello hello hello</p>"_s), GetParam(), configurationWithFindOverlayInUIProcess(findOverlayInUIProcess) };
        TestWKWebView *webView { page.webView() };
        PrivateFindSPITester find { webView };

        NSArray<NSNumber *> *viewportWidths { [webView objectByEvaluatingJavaScript:@"[innerWidth, document.documentElement.clientWidth]"] };
        CGFloat clientWidth { [viewportWidths[1] doubleValue] };
        CGFloat scrollbarWidth { [viewportWidths[0] doubleValue] - clientWidth };
        ASSERT_GT(scrollbarWidth, 0);
        CGFloat scrollbarX { clientWidth + scrollbarWidth / 2 };

        auto points { WTF::map(samples, [](auto& sample) {
            return sample.point;
        }) };
        points.appendList({ CGPoint { scrollbarX, 40 }, CGPoint { scrollbarX, 300 } });

        // Two equal captures in a row so that nothing is read while the page draws or the overlay fades in.
        auto stableValues { [webView, &points](NOESCAPE const Function<bool(const Vector<int>&)>& showsExpectedState) {
            Vector<int> values;
            Vector<int> previousValues;
            EXPECT_TRUE(Util::waitFor([&] {
                previousValues = std::exchange(values, windowRedValues(webView, points));
                return values.size() == points.size() && values == previousValues && showsExpectedState(values);
            }));
            return values;
        } };

        auto valuesBeforeFind { stableValues([](auto& capturedValues) {
            return capturedValues[0] == 255;
        }) };
        ASSERT_EQ(valuesBeforeFind.size(), points.size());

        EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchCount, 32u);
        if (findOverlayInUIProcess)
            EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));

        auto values { stableValues([&](auto& capturedValues) {
            return capturedValues[0] <= dimOverWhite + 2;
        }) };
        ASSERT_EQ(values.size(), points.size());
        int dim { values[0] };
        for (size_t i = 0; i < samples.size(); ++i) {
            auto& sample { samples[i] };
            switch (sample.expected) {
            case Expected::Dim:
                EXPECT_NEAR(values[i], dimOverWhite, 2) << sample.description.characters() << " at (" << sample.point.x << ", " << sample.point.y << ")";
                break;
            case Expected::White:
                EXPECT_GE(values[i], 253) << sample.description.characters() << " at (" << sample.point.x << ", " << sample.point.y << ")";
                break;
            case Expected::Shadow:
                EXPECT_LE(values[i], dim - 3) << sample.description.characters() << " at (" << sample.point.x << ", " << sample.point.y << ")";
                EXPECT_GE(values[i], dim / 2) << sample.description.characters() << " at (" << sample.point.x << ", " << sample.point.y << ")";
                break;
            }
        }
        for (size_t i = samples.size(); i < points.size(); ++i)
            EXPECT_EQ(values[i], valuesBeforeFind[i]) << "scrollbar at (" << points[i].x << ", " << points[i].y << ")";
        EXPECT_EQ(findOverlayLayerStates(webView).size(), findOverlayInUIProcess ? 1u : 0u);
    }
}

TEST_P(FindOverlay, ChildOnlyMatchShowsOverlayWithoutMainFrameCommit)
{
    loadPage(mainAndChildFrame("nothing"_s, "hello"_s));
    CGRect childMatchRect { textRectInView(webView, { 0 }, @"hello", 1) };

    // Stopped before the find because the find makes the main frame's process commit the child frame's origin.
    std::optional<StoppedProcess> stoppedMainFrame;
    if (hasOwnProcess(webView, { 0 }))
        stoppedMainFrame.emplace(processIdentifier(webView, { }));

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    if (!stoppedMainFrame) {
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_EQ([findDelegate matchCount], 2u);
    }
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
    if (stoppedMainFrame)
        EXPECT_EQ([[webView _findMatchRectsByFrameForTesting] count], 1u);

    expectPageDimmed(webView);
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(childMatchRect);
    }));

    if (stoppedMainFrame) {
        stoppedMainFrame.reset();
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_EQ([findDelegate matchCount], 2u);
    }
}

TEST_P(FindOverlay, IncrementalFindWithStoppedChildKeepsSingleDim)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s));

    [webView _findString:@"hell" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
    uint64_t generation { findMatchRectsGeneration(webView) };

    {
        std::optional<StoppedProcess> stoppedChild;
        if (hasOwnProcess(webView, { 0 }))
            stoppedChild.emplace(processIdentifier(webView, { 0 }));

        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        EXPECT_TRUE(Util::waitFor([&] {
            return findMatchRectsGeneration(webView) > generation;
        }));

        auto values { stableRedValues(webView, { mainDimPoint, childDimPoint }) };
        ASSERT_EQ(values.size(), 2u);
        EXPECT_NEAR(values[0], dimOverWhite, 2);
        EXPECT_NEAR(values[1], dimOverWhite, 6);

        [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').style.width = '600px'; document.querySelector('iframe').style.height = '420px'"];
        waitForRenderingUpdateInMainFrame(webView);
        Vector<CGPoint> exposedPoints { { 550, 200 }, { 650, 300 }, { 680, 550 }, { 150, 500 }, { 450, 560 } };
        auto exposedValues { stableRedValues(webView, exposedPoints) };
        ASSERT_EQ(exposedValues.size(), exposedPoints.size());
        for (size_t i = 0; i < exposedPoints.size(); ++i)
            EXPECT_NEAR(exposedValues[i], dimOverWhite, 4) << "at (" << exposedPoints[i].x << ", " << exposedPoints[i].y << ")";
        auto layers { findOverlayLayerStates(webView) };
        ASSERT_EQ(layers.size(), 1u);
        EXPECT_EQ(layers[0].opacity, 1);
    }

    EXPECT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
}

TEST_P(FindOverlay, HideFindUIWithStoppedChildShowsNoOverlay)
{
    loadPage(mainAndChildFrame("nothing"_s, "hello"_s));

    {
        std::optional<StoppedProcess> stoppedChild;
        if (hasOwnProcess(webView, { 0 }))
            stoppedChild.emplace(processIdentifier(webView, { 0 }));

        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        [webView _hideFindUI];
    }

    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
    expectPageUndimmed(webView);
}

TEST_P(FindOverlay, CrashedChildFrameStaysDimmed)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s));
    CGRect mainMatchRect { textRectInView(webView, { }, @"hello", 1) };
    CGRect childMatchRect { textRectInView(webView, { 0 }, @"hello", 1) };

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(childMatchRect);
    }));

    bool childFrameCrashes { hasOwnProcess(webView, { 0 }) };
    if (childFrameCrashes) {
        pid_t childProcessIdentifier { processIdentifier(webView, { 0 }) };
        ASSERT_NE(childProcessIdentifier, 0);
        StoppedProcess stoppedMainFrame { processIdentifier(webView, { }) };
        kill(childProcessIdentifier, SIGKILL);
        while (!kill(childProcessIdentifier, 0))
            Util::spinRunLoop();
        EXPECT_TRUE(Util::waitFor([&] {
            return WindowCapture { webView }.maximumRed(childMatchRect) <= dimOverWhite + 4;
        }));
    }
    [webView waitForNextPresentationUpdate];

    auto values { stableRedValues(webView, { mainDimPoint, childDimPoint, { 150, 400 }, { 450, 200 } }) };
    ASSERT_EQ(values.size(), 4u);
    EXPECT_NEAR(values[0], dimOverWhite, 2);
    for (size_t i = 1; i < values.size(); ++i)
        EXPECT_NEAR(values[i], dimOverWhite, 4) << "child frame point " << i;
    Vector<CGRect> holes { mainMatchRect };
    if (!childFrameCrashes)
        holes.append(childMatchRect);
    EXPECT_TRUE(Util::waitFor([&] {
        return showsHoles(webView, holes);
    }));
    auto layers { findOverlayLayerStates(webView) };
    ASSERT_EQ(layers.size(), 1u);
    EXPECT_EQ(layers[0].opacity, 1);
}

TEST_P(FindOverlay, DecoratedChildFrameIsDimmedOnce)
{
    struct DecoratedChildFrame {
        ASCIILiteral description;
        ASCIILiteral mainMarkup;
        Vector<CGPoint> pointsInView;
        Vector<CGPoint> pointsInChildFrame;
        bool checksScrollbarColors { false };
    };

    static constexpr auto childMarkup { "<style>body { margin: 0; width: 1400px; height: 2000px; background: white }"
        "p { position: absolute; margin: 0; font: 16px/20px monospace }"
        "#fixed { position: fixed; left: 300px; top: 150px; width: 50px; height: 50px; background: #33aa33 }</style>"
        "<p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 80px'>hello</p><div id='fixed'></div>"_s };

    Vector<DecoratedChildFrame> variants {
        { "parent content over the child frame"_s, "<style>body { margin: 0; background: white }"
            "#cover { position: absolute; left: 330px; top: 160px; width: 150px; height: 100px; background: #3366cc; z-index: 1 }</style><div id='cover'></div>"
            "<iframe src='https://b.com/child' style='position: absolute; left: 20px; top: 40px; width: 500px; height: 300px; border: 2px solid #545454'></iframe>"_s,
            { { 405, 210 }, { 21, 150 }, { 700, 400 } }, { { 150, 250 }, { 325, 175 } }, true },
        { "overflow:hidden ancestor"_s, "<style>body { margin: 0; background: #ffeecc }</style>"
            "<div style='position: absolute; left: 20px; top: 40px; width: 300px; height: 200px; overflow: hidden'>"
            "<iframe src='https://b.com/child' style='width: 500px; height: 300px; border: none'></iframe></div>"_s,
            { { 420, 140 }, { 170, 290 }, { 700, 400 } }, { { 150, 150 }, { 280, 180 } } },
        { "border-radius"_s, "<style>body { margin: 0; background: #ffeecc }</style>"
            "<iframe src='https://b.com/child' style='position: absolute; left: 20px; top: 40px; width: 460px; height: 260px; border: 8px solid #cc3333; padding: 12px; border-radius: 40px'></iframe>"_s,
            { { 24, 200 }, { 34, 200 }, { 700, 400 } }, { { 1.5, 1.5 }, { 1.5, 258.5 }, { 150, 230 } } },
    };

    for (auto& variant : variants) {
        SCOPED_TRACE(variant.description.characters());
        auto mainMarkup { makeString("<p style='position: absolute; left: 600px; top: 20px; margin: 0; font: 16px/20px monospace'>hello</p>"_s, variant.mainMarkup) };
        FindTestPage page { "/main"_s, GetParam(), configurationWithFindOverlayInUIProcess(true), htmlResources({ { "/main"_s, mainMarkup }, { "/child"_s, childMarkup } }) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];

        CGPoint childOrigin { contentOriginInView(webView, { 0 }) };
        NSArray<NSNumber *> *clientSize { [webView objectByEvaluatingJavaScript:@"[document.documentElement.clientWidth, document.documentElement.clientHeight]" inFrame:frameInfo(webView, { 0 }).get()] };
        CGFloat clientWidth { clientSize[0].doubleValue };
        CGFloat clientHeight { clientSize[1].doubleValue };
        auto points { variant.pointsInView };
        for (auto point : variant.pointsInChildFrame)
            points.append({ childOrigin.x + point.x, childOrigin.y + point.y });
        size_t scrollbarPointIndex { points.size() };
        points.append({ childOrigin.x + clientWidth + 7, childOrigin.y + clientHeight - 20 });
        points.append({ childOrigin.x + clientWidth + 7, childOrigin.y + 20 });
        points.append({ childOrigin.x + clientWidth - 20, childOrigin.y + clientHeight + 7 });
        points.append({ childOrigin.x + 20, childOrigin.y + clientHeight + 7 });
        points.append({ childOrigin.x + clientWidth + 7, childOrigin.y + clientHeight + 7 });
        CGRect childMatchRect { textRectInView(webView, { 0 }, @"hello", 1) };

        auto before { stableColors(webView, points) };
        ASSERT_EQ(before.size(), points.size());
        if (variant.checksScrollbarColors) {
            EXPECT_LT(before[scrollbarPointIndex][0], 250);
            EXPECT_LT(before[scrollbarPointIndex + 1][0], 200);
        }

        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
        size_t pagePointIndex { variant.pointsInView.size() - 1 };
        // A busy window server can show one frame of the fade-in twice, so wait until the page outside the child frame is dimmed.
        auto after { stableColors(webView, points, [&](auto& capture) {
            return std::abs(capture.red(points[pagePointIndex]) - dimmed(before[pagePointIndex][0])) <= 3;
        }) };
        ASSERT_EQ(after.size(), points.size());
        for (size_t i = 0; i < points.size(); ++i) {
            for (size_t channel = 0; channel < 3; ++channel)
                EXPECT_NEAR(after[i][channel], dimmed(before[i][channel]), 3) << "at (" << points[i].x << ", " << points[i].y << ") channel " << channel << " was " << before[i][channel];
        }

        EXPECT_TRUE(Util::waitFor([&] {
            return WindowCapture { webView }.showsHole(childMatchRect);
        }));
    }
}

TEST_P(FindOverlay, OverlayIsSharpUnderMagnification)
{
    for (bool usesDelegatedPageScaling : { true, false }) {
        SCOPED_TRACE(usesDelegatedPageScaling);
        RetainPtr configuration { configurationWithFindOverlayInUIProcess(true) };
        setFeatureEnabled(configuration.get(), @"UnifiedMacZoomEnabled", usesDelegatedPageScaling);
        loadPage(mainAndChildFrame("hello"_s, "hello"_s), configuration);
        CGRect mainMatchRect { scaledRect(textRectInView(webView, { }, @"hello", 1), 2) };
        CGRect childMatchRect { scaledRect(textRectInView(webView, { 0 }, @"hello", 1), 2) };

        [webView setAllowsMagnification:YES];
        [webView setMagnification:2 centeredAtPoint:CGPointZero];
        [webView waitForNextPresentationUpdate];
        [webView waitForNextPresentationUpdate];
        EXPECT_EQ([webView magnification], 2);

        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        CGFloat contentsScale { (usesDelegatedPageScaling ? 2 : 1) * [[webView window] backingScaleFactor] };
        EXPECT_TRUE(waitForFindOverlayLayer(webView, [&](auto& layer) {
            return isShownAfterFadingIn(layer) && !layer.tileContentsScales.isEmpty() && std::ranges::all_of(layer.tileContentsScales, [&](CGFloat scale) {
                return scale == contentsScale;
            });
        }));

        EXPECT_TRUE(Util::waitFor([&] {
            return showsHoles(webView, { mainMatchRect, childMatchRect });
        }));
        if (!usesDelegatedPageScaling)
            continue;
        WindowCapture capture { webView };
        for (auto rect : { mainMatchRect, childMatchRect }) {
            int rampWidth { capture.holeEdgeRampWidth(rect) };
            EXPECT_GE(rampWidth, 0);
            EXPECT_LE(rampWidth, 1);
        }
    }
}

TEST_P(FindOverlay, HolesAlignInRightToLeftAndVerticalRoots)
{
    // A document that overflows along the inline axis has its scroll origin away from the top left.
    for (auto [documentStyle, bodySize] : { std::pair { "direction: rtl"_s, "width: 1200px"_s }, { "writing-mode: vertical-lr; direction: rtl"_s, "width: 1200px; height: 1200px"_s } }) {
        SCOPED_TRACE(documentStyle.characters());
        auto body { makeString("<style>html { "_s, documentStyle, " } body { margin: 0; "_s, bodySize, "; background: white } p { margin: 20px; font: 16px/20px monospace }</style><p>hello</p><p>hello</p>"_s) };
        FrameSpec root {
            .body = body,
            .children = { { .host = "b.com"_s, .body = body, .iframeAttributes = "style='width: 400px; height: 300px; border: none'"_s } },
        };
        FindTestPage page { root, GetParam(), configurationWithFindOverlayInUIProcess(true) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        CGRect mainMatchRect { textRectInView(webView, { }, @"hello", 1) };
        CGRect childMatchRect { textRectInView(webView, { 0 }, @"hello", 1) };
        EXPECT_TRUE(CGRectContainsRect(CGRectMake(0, 0, 800, 600), mainMatchRect));
        EXPECT_TRUE(CGRectContainsRect(CGRectMake(0, 0, 800, 600), childMatchRect));

        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
        EXPECT_TRUE(Util::waitFor([&] {
            return showsHoles(webView, { mainMatchRect, childMatchRect });
        }));
    }
}

void FindOverlay::checkSubpixelChildFrameHolesMatchWithoutSiteIsolation(SubpixelHolesRequest request, CGFloat deviceScale, CGFloat magnification)
{
    // Layout puts the child frame's content box (40.3, 69.3) at (40, 69) while the child frame's layers are at (40.5, 69.5) at scale 2.
    static constexpr CGRect childContentBox { { 40.3, 69.3 }, { 460, 260 } };
    static constexpr CGPoint childBorderPoint { 24.3, 199.3 };
    static constexpr CGPoint childBackgroundPoint { 390, 280 };
    static constexpr CGPoint mainBackgroundPoint { 200, 30 };
    static constexpr RGB childBorderColor { 204, 51, 51 };
    static constexpr RGB mainBackgroundColor { 255, 238, 204 };
    auto mainMarkup { makeString(matchStyle, "<style>body { background: #ffeecc }</style><p style='left: 340px; top: 10px'>build</p>"
        "<iframe src='https://b.com/child' style='position: absolute; left: 20.3px; top: 49.3px; width: 460px; height: 260px; border: 8px solid #cc3333; padding: 12px; border-radius: 40px'></iframe>"_s) };
    auto childMarkup { makeString(matchStyle, "<style>body { width: 1400px; height: 2000px }</style>"
        "<p style='left: 20px; top: 20px'>build</p><p style='left: 20px; top: 80px'>rebuild the build</p><p style='left: 200px; top: 1500px'>build below the fold</p>"
        "<p style='left: -24px; top: 140px'>build</p>"_s) };
    auto childWithGrandchildMarkup { makeString(matchStyle, "<style>body { background: #ddeeff }</style>"
        "<iframe src='https://c.com/grandchild' style='position: absolute; left: 30.6px; top: 40.2px; width: 300px; height: 150px; border: 3px solid #3366cc'></iframe>"_s) };
    auto grandchildMarkup { makeString(matchStyle, "<p style='left: 10px; top: 10px'>build</p><p style='left: 10px; top: 60px'>build again</p>"_s) };

    struct ChildFrameCapture {
        String holeRects;
        Vector<RGB> before;
        Vector<RGB> after;
    };
    struct PixelComparison {
        size_t comparedPixelCount { 0 };
        size_t differingPixelCount { 0 };
        int largestDifference { 0 };
    };
    auto comparePixels { [](const ChildFrameCapture& reference, const ChildFrameCapture& capture) {
        PixelComparison comparison;
        if (capture.before.size() != reference.before.size() || capture.after.size() != reference.after.size() || reference.after.size() != reference.before.size())
            return comparison;
        for (size_t i = 0; i < reference.after.size(); ++i) {
            if (capture.before[i] != reference.before[i])
                continue;
            ++comparison.comparedPixelCount;
            int difference { 0 };
            for (size_t channel = 0; channel < 3; ++channel)
                difference = std::max(difference, std::abs(capture.after[i][channel] - reference.after[i][channel]));
            comparison.largestDifference = std::max(comparison.largestDifference, difference);
            if (difference > 2)
                ++comparison.differingPixelCount;
        }
        return comparison;
    } };

    bool referenceUsesFindOverlayInUIProcess { GetParam() == SiteIsolation::On };

    static constexpr auto countFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay) };
    auto captureChildFrame { [referenceUsesFindOverlayInUIProcess, &mainMarkup, &childWithGrandchildMarkup, &childMarkup, &grandchildMarkup, &comparePixels](SubpixelHolesRequest request, SiteIsolation siteIsolation, bool findOverlayInUIProcess, CGFloat deviceScale, CGFloat magnification, const ChildFrameCapture* reference) {
        bool isNested { request == SubpixelHolesRequest::FindInGrandchildFrame };
        RetainPtr configuration { configurationWithFindOverlayInUIProcess(findOverlayInUIProcess) };
        // Put the grandchild frame in a third process so that its holes are placed through two remote frames.
        if (siteIsolation == SiteIsolation::On && isNested)
            setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
        // Match the UI process overlay which paints without accelerated drawing.
        if (!referenceUsesFindOverlayInUIProcess)
            [[configuration preferences] _setAcceleratedDrawingEnabled:NO];
        FindTestPage page { "/main"_s, siteIsolation, configuration, htmlResources({ { "/main"_s, mainMarkup }, { "/child"_s, isNested ? childWithGrandchildMarkup : childMarkup }, { "/grandchild"_s, grandchildMarkup } }) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        EXPECT_EQ(hasOwnProcess(webView, { 0 }), siteIsolation == SiteIsolation::On);
        if (isNested)
            EXPECT_EQ(processIdentifier(webView, { 0, 0 }) != processIdentifier(webView, { 0 }), siteIsolation == SiteIsolation::On);
        NSString *query { request == SubpixelHolesRequest::CountWithChildFrameMatchOnly ? @"rebuild" : @"build" };
        Vector<unsigned> matchFramePath { isNested ? Vector<unsigned> { 0, 0 } : Vector<unsigned> { 0 } };
        Vector<unsigned> occurrences { request == SubpixelHolesRequest::FindWithMainFrameMatch ? Vector<unsigned> { 0, 1, 2 } : request == SubpixelHolesRequest::CountWithChildFrameMatchOnly ? Vector<unsigned> { 0 } : Vector<unsigned> { 0, 1 } };
        auto childMatchRects { WTF::map(occurrences, [&](unsigned occurrence) {
            return scaledRect(textRectInView(webView, matchFramePath, query, occurrence), magnification);
        }) };

        [webView _setOverrideDeviceScaleFactor:deviceScale];
        [webView setAllowsMagnification:YES];
        [webView setMagnification:magnification centeredAtPoint:CGPointZero];
        [webView waitForNextPresentationUpdate];
        EXPECT_EQ([webView magnification], magnification);

        auto pointInView { [magnification](CGPoint point) {
            return CGPointMake(point.x * magnification, point.y * magnification);
        } };
        RGB childBackgroundColor { isNested ? RGB { 221, 238, 255 } : RGB { 255, 255, 255 } };
        auto showsColors { [&childBackgroundColor, &pointInView](const WindowCapture& capture, NOESCAPE const Function<int(int)>& transform) {
            return std::ranges::all_of(Vector<std::pair<CGPoint, RGB>> { { childBorderPoint, childBorderColor }, { childBackgroundPoint, childBackgroundColor }, { mainBackgroundPoint, mainBackgroundColor } }, [&](auto& pointAndColor) {
                auto color { capture.color(pointInView(pointAndColor.first)) };
                for (size_t channel = 0; channel < 3; ++channel) {
                    if (std::abs(color[channel] - transform(pointAndColor.second[channel])) > 3)
                        return false;
                }
                return true;
            });
        } };
        Function<bool(const WindowCapture&)> isDrawnAtScale { [&showsColors](const WindowCapture& capture) {
            return showsColors(capture, [](int value) {
                return value;
            });
        } };
        Function<bool(const WindowCapture&)> isDimmedWithHoles { [&showsColors, &childMatchRects](const WindowCapture& capture) {
            return showsColors(capture, dimmed) && std::ranges::all_of(childMatchRects, [&](auto& rect) {
                return capture.showsHole(rect);
            });
        } };

        CGRect childContentBoxInView { CGRectIntersection(scaledRect(childContentBox, magnification), [webView bounds]) };
        ChildFrameCapture capture;
        capture.before = stableDevicePixelColors(webView, childContentBoxInView, isDrawnAtScale);

        if (request != SubpixelHolesRequest::CountWithChildFrameMatchOnly) {
            [webView _findString:query options:overlayFindOptions maxCount:1000];
            EXPECT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
            EXPECT_EQ([findDelegate matchCount], isNested ? 3u : 6u);
        } else {
            [webView _countStringMatches:query options:countFindOptions maxCount:1000];
            EXPECT_TRUE(Util::waitFor([&] {
                return [findDelegate countCallbackCount] >= 1;
            }));
            EXPECT_EQ([findDelegate countedMatchCount], 1u);
        }
        if (findOverlayInUIProcess) {
            EXPECT_TRUE(waitForFindOverlayLayer(webView, [&](auto& layer) {
                return isShownAfterFadingIn(layer) && !layer.opacityAnimation && !layer.tileContentsScales.isEmpty() && std::ranges::all_of(layer.tileContentsScales, [&](CGFloat scale) {
                    return scale == deviceScale * magnification;
                });
            }));
        }

        if (!reference) {
            capture.after = stableDevicePixelColors(webView, childContentBoxInView, isDimmedWithHoles);
            if (findOverlayInUIProcess) {
                [webView waitForNextPresentationUpdate];
                capture.holeRects = findOverlayHoleRects(webView);
                EXPECT_FALSE(capture.holeRects.isEmpty());
            }
            return capture;
        }

        if (findOverlayInUIProcess && !reference->holeRects.isNull()) {
            bool hasReferenceHoleRects { Util::waitFor([&] {
                return findOverlayHoleRects(webView) == reference->holeRects;
            }) };
            capture.holeRects = findOverlayHoleRects(webView);
            EXPECT_WK_STREQ(reference->holeRects, capture.holeRects);
            if (!hasReferenceHoleRects)
                return capture;
        }

        PixelComparison comparison;
        EXPECT_TRUE(Util::waitFor([&] {
            capture.after = stableDevicePixelColors(webView, childContentBoxInView, isDimmedWithHoles);
            comparison = comparePixels(*reference, capture);
            return !comparison.differingPixelCount && comparison.comparedPixelCount > reference->after.size() / 2;
        }, 20));
        EXPECT_GT(comparison.comparedPixelCount, reference->after.size() / 2) << "of " << reference->after.size() << " device pixels";
        EXPECT_EQ(comparison.differingPixelCount, 0u) << "of " << comparison.comparedPixelCount << " device pixels compared; the largest difference is " << comparison.largestDifference;
        return capture;
    } };

    auto reference { captureChildFrame(request, SiteIsolation::Off, referenceUsesFindOverlayInUIProcess, deviceScale, magnification, nullptr) };
    if (HasFailure())
        return;
    captureChildFrame(request, GetParam(), true, deviceScale, magnification, &reference);
}

TEST_P(FindOverlay, SubpixelChildFrameHolesMatchWithoutSiteIsolationForFindAtDeviceScale2)
{
    checkSubpixelChildFrameHolesMatchWithoutSiteIsolation(SubpixelHolesRequest::FindWithMainFrameMatch, 2, 1);
}

TEST_P(FindOverlay, SubpixelChildFrameHolesMatchWithoutSiteIsolationForCountAtMagnification2)
{
    checkSubpixelChildFrameHolesMatchWithoutSiteIsolation(SubpixelHolesRequest::CountWithChildFrameMatchOnly, 1, 2);
}

TEST_P(FindOverlay, SubpixelChildFrameHolesMatchWithoutSiteIsolationForNestedFindAtDeviceScale2)
{
    checkSubpixelChildFrameHolesMatchWithoutSiteIsolation(SubpixelHolesRequest::FindInGrandchildFrame, 2, 1);
}

TEST_P(FindOverlay, SubpixelChildFrameHolesMatchWithoutSiteIsolationForNestedFindAtMagnification2)
{
    checkSubpixelChildFrameHolesMatchWithoutSiteIsolation(SubpixelHolesRequest::FindInGrandchildFrame, 1, 2);
}

TEST_P(FindOverlay, ChildFrameHolesFollowContainerScrolledByUIProcess)
{
    // The main frame's process is stopped during the scroll, so the sent child frame origin is out of date.
    static constexpr auto countFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay) };
    auto mainMarkup { makeString(matchStyle, "<div style='position: absolute; left: 20px; top: 40px; width: 500px; height: 400px; overflow: scroll'>"
        "<iframe src='https://b.com/child' style='position: absolute; left: 20.3px; top: 120.3px; width: 400px; height: 200px; border: none'></iframe>"
        "<div style='height: 2000px'></div></div>"_s) };
    auto childMarkup { makeString(matchStyle, "<p style='left: 20px; top: 20px'>rebuild</p><p style='left: 20px; top: 80px'>rebuild it</p>"_s) };
    FindTestPage page { "/main"_s, GetParam(), findOverlayConfiguration(), htmlResources({ { "/main"_s, mainMarkup }, { "/child"_s, childMarkup } }) };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];
    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    bool childHasOwnProcess { hasOwnProcess(webView, { 0 }) };
    EXPECT_EQ(childHasOwnProcess, GetParam() == SiteIsolation::On);
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];

    [webView _countStringMatches:@"rebuild" options:countFindOptions maxCount:1000];
    EXPECT_TRUE(Util::waitFor([&] {
        return [findDelegate countCallbackCount] >= 1;
    }));
    EXPECT_EQ([findDelegate countedMatchCount], 2u);
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
    auto matchRects { unselectedMatchRects(webView, @"rebuild", { { 0 } }) };
    EXPECT_EQ(matchRects.size(), 2u);
    EXPECT_TRUE(Util::waitFor([&] {
        return showsHoles(webView, matchRects);
    }));
    waitForRenderingUpdateInMainFrame(webView);
    [webView waitForNextPresentationUpdate];
    auto holeRects { [webView] {
        if (findOverlayLayerStates(webView).size() != 1)
            return Vector<CGRect> { };
        Vector<CGRect> rects;
        for (NSValue *rect in [webView _findOverlayHoleRectsForTesting])
            rects.append(rect.rectValue);
        std::ranges::sort(rects, { }, [](auto& rect) {
            return std::pair { rect.origin.y, rect.origin.x };
        });
        return rects;
    } };
    auto rectsBeforeScroll { holeRects() };
    ASSERT_EQ(rectsBeforeScroll.size(), 2u);
    auto isScrolledBy100 { [&rectsBeforeScroll](const Vector<CGRect>& rects) {
        if (rects.size() != rectsBeforeScroll.size())
            return false;
        for (size_t i = 0; i < rects.size(); ++i) {
            if (std::abs(CGRectGetMinX(rects[i]) - CGRectGetMinX(rectsBeforeScroll[i])) > 1 || std::abs(CGRectGetMinY(rects[i]) - (CGRectGetMinY(rectsBeforeScroll[i]) - 100)) > 1)
                return false;
        }
        return true;
    } };

    CGPoint pointOverContainer { [webView convertPoint:CGPointMake(260, 100) toView:nil] };
    if (childHasOwnProcess) {
        StoppedProcess stoppedMainFrame { processIdentifier(webView, { }) };
        [webView wheelEventAtPoint:pointOverContainer wheelDelta:CGSizeMake(0, -100)];
        // A layer tree commit from the child frame's process updates the overlay.
        [webView objectByEvaluatingJavaScript:@"document.body.style.background = '#fffffe'; true" inFrame:childFrame.get()];
        EXPECT_TRUE(Util::waitFor([&] {
            return isScrolledBy100(holeRects());
        }));
    } else
        [webView wheelEventAtPoint:pointOverContainer wheelDelta:CGSizeMake(0, -100)];

    EXPECT_TRUE(Util::waitFor([&] {
        return isScrolledBy100(holeRects());
    }));

    waitForRenderingUpdateInMainFrame(webView);
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(isScrolledBy100(holeRects()));
}

TEST_P(FindOverlay, ChildFrameHolesInFrameSizedClippingContainerMatchWithoutSiteIsolation)
{
    auto mainMarkup { makeString(matchStyle, "<div style='position: absolute; left: 20.3px; top: 49.3px; width: 400px; height: 300px; overflow: hidden'>"
        "<iframe src='https://b.com/child' style='display: block; width: 400px; height: 300px; border: none'></iframe></div>"_s) };
    auto childMarkup { makeString(matchStyle, "<p style='left: -24px; top: 20px'>rebuild</p><p style='left: 20px; top: -10px'>rebuild</p><p style='left: 20px; top: 80px'>rebuild it</p>"_s) };

    auto holeRects { [&mainMarkup, &childMarkup](SiteIsolation siteIsolation, const String& reference) {
        RetainPtr configuration { configurationWithFindOverlayInUIProcess(true) };
        FindTestPage page { "/main"_s, siteIsolation, configuration, htmlResources({ { "/main"_s, mainMarkup }, { "/child"_s, childMarkup } }) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        EXPECT_EQ(hasOwnProcess(webView, { 0 }), siteIsolation == SiteIsolation::On);
        [webView _setOverrideDeviceScaleFactor:2];
        [webView waitForNextPresentationUpdate];

        [webView _findString:@"rebuild" options:overlayFindOptions maxCount:1000];
        EXPECT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_EQ([findDelegate matchCount], 3u);
        EXPECT_TRUE(waitForFindOverlayLayer(webView, [](auto& layer) {
            return isShownAfterFadingIn(layer) && !layer.tileContentsScales.isEmpty() && std::ranges::all_of(layer.tileContentsScales, [](CGFloat scale) {
                return scale == 2;
            });
        }));
        if (!reference.isNull()) {
            EXPECT_TRUE(Util::waitFor([&] {
                return findOverlayHoleRects(webView) == reference;
            }));
        }
        waitForRenderingUpdateInMainFrame(webView);
        [webView waitForNextPresentationUpdate];
        return findOverlayHoleRects(webView);
    } };

    auto reference { holeRects(SiteIsolation::Off, { }) };
    EXPECT_FALSE(reference.isEmpty());
    EXPECT_WK_STREQ(reference, holeRects(GetParam(), reference));
}

TEST_P(FindOverlay, HolesFollowMovedChildFrameWithoutMainFrameMatches)
{
    // The main frame has no matches, so moving the child frame invalidates no match rects.
    static constexpr auto countFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay) };
    auto mainMarkup { makeString(matchStyle, "<div id='box' style='position: absolute; left: 600px; top: 450px; width: 40px; height: 40px; background: #3366cc'></div>"
        "<iframe src='https://b.com/child' style='position: absolute; left: 20.3px; top: 49.3px; width: 400px; height: 300px; border: none'></iframe>"_s) };
    auto childMarkup { makeString(matchStyle, "<p style='left: 20px; top: 20px'>rebuild</p><p style='left: 20px; top: 80px'>rebuild it</p>"_s) };

    auto holeRectsAfterMove { [&mainMarkup, &childMarkup](SiteIsolation siteIsolation, const String& reference) {
        RetainPtr configuration { configurationWithFindOverlayInUIProcess(true) };
        FindTestPage page { "/main"_s, siteIsolation, configuration, htmlResources({ { "/main"_s, mainMarkup }, { "/child"_s, childMarkup } }) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        bool childHasOwnProcess { hasOwnProcess(webView, { 0 }) };
        EXPECT_EQ(childHasOwnProcess, siteIsolation == SiteIsolation::On);
        auto mainFrameID { frameIdentifier(webView, { }) };
        auto childFrameID { frameIdentifier(webView, { 0 }) };
        [webView _setOverrideDeviceScaleFactor:2];
        [webView waitForNextPresentationUpdate];

        [webView _countStringMatches:@"rebuild" options:countFindOptions maxCount:1000];
        EXPECT_TRUE(Util::waitFor([&] {
            return [findDelegate countCallbackCount] >= 1;
        }));
        EXPECT_EQ([findDelegate countedMatchCount], 2u);
        EXPECT_TRUE(waitForFindOverlayLayer(webView, [](auto& layer) {
            return isShownAfterFadingIn(layer) && !layer.tileContentsScales.isEmpty() && std::ranges::all_of(layer.tileContentsScales, [](CGFloat scale) {
                return scale == 2;
            });
        }));
        auto matchRects { unselectedMatchRects(webView, @"rebuild", { { 0 } }) };
        EXPECT_EQ(matchRects.size(), 2u);
        EXPECT_TRUE(Util::waitFor([&] {
            return showsHoles(webView, matchRects);
        }));

        if (childHasOwnProcess) {
            EXPECT_TRUE(Util::waitFor([&] {
                return hasRemoteChildOrigin(webView, mainFrameID, childFrameID, CGPointMake(20, 49));
            }));
            NSUInteger mainFrameReceivedCount { receivedFindOverlayDataCount(webView, mainFrameID) };
            for (NSString *color : @[ @"#cc3333", @"#33aa33", @"#3366cc" ]) {
                [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"document.getElementById('box').style.background = '%@'", color]];
                waitForRenderingUpdateInMainFrame(webView);
            }
            [webView waitForNextPresentationUpdate];
            EXPECT_EQ(receivedFindOverlayDataCount(webView, mainFrameID), mainFrameReceivedCount);
        }

        [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').style.left = '181.3px'"];
        if (childHasOwnProcess && !Util::waitFor([&] { return hasRemoteChildOrigin(webView, mainFrameID, childFrameID, CGPointMake(181, 49)); })) {
            ADD_FAILURE() << "The main frame process did not send where layout puts the moved child frame";
            return String { };
        }
        matchRects = unselectedMatchRects(webView, @"rebuild", { { 0 } });
        EXPECT_EQ(matchRects.size(), 2u);
        EXPECT_GT(CGRectGetMinX(matchRects[0]), 200);
        EXPECT_TRUE(Util::waitFor([&] {
            return showsHoles(webView, matchRects);
        }));

        if (!reference.isNull()) {
            EXPECT_TRUE(Util::waitFor([&] {
                return findOverlayHoleRects(webView) == reference;
            }));
        }
        [webView waitForNextPresentationUpdate];
        return findOverlayHoleRects(webView);
    } };

    auto reference { holeRectsAfterMove(SiteIsolation::Off, { }) };
    EXPECT_FALSE(reference.isEmpty());
    if (GetParam() == SiteIsolation::On)
        EXPECT_WK_STREQ(reference, holeRectsAfterMove(SiteIsolation::On, reference));
}

TEST_P(FindOverlay, ChildFrameHolesKeepLayoutRoundingAfterFailedFind)
{
    static constexpr auto countFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay) };
    auto mainMarkup { makeString(matchStyle, "<iframe src='https://b.com/child' style='position: absolute; left: 20.3px; top: 49.3px; width: 400px; height: 300px; border: none'></iframe>"_s) };
    auto childMarkup { makeString(matchStyle, "<p style='left: 20px; top: 20px'>rebuild</p><p style='left: 20px; top: 80px'>rebuild it</p>"_s) };

    auto holeRectsAfterFailedFind { [&mainMarkup, &childMarkup](SiteIsolation siteIsolation, const String& reference) {
        RetainPtr configuration { configurationWithFindOverlayInUIProcess(true) };
        FindTestPage page { "/main"_s, siteIsolation, configuration, htmlResources({ { "/main"_s, mainMarkup }, { "/child"_s, childMarkup } }) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        bool childHasOwnProcess { hasOwnProcess(webView, { 0 }) };
        EXPECT_EQ(childHasOwnProcess, siteIsolation == SiteIsolation::On);
        auto mainFrameID { frameIdentifier(webView, { }) };
        auto childFrameID { frameIdentifier(webView, { 0 }) };
        auto matchRects { unselectedMatchRects(webView, @"rebuild", { { 0 } }) };
        EXPECT_EQ(matchRects.size(), 2u);
        [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').focus()"];
        EXPECT_TRUE(Util::waitFor([&] {
            return [frameInfo(webView, { 0 }) _isFocused];
        }));
        [webView _setOverrideDeviceScaleFactor:2];
        [webView waitForNextPresentationUpdate];

        auto countAndWaitForHoles { [webView, &findDelegate, &matchRects, childHasOwnProcess, mainFrameID, childFrameID, &reference](NSUInteger countCallbackCount) {
            [webView _countStringMatches:@"rebuild" options:countFindOptions maxCount:1000];
            EXPECT_TRUE(Util::waitFor([&] {
                return [findDelegate countCallbackCount] >= countCallbackCount;
            }));
            EXPECT_EQ([findDelegate countedMatchCount], 2u);
            EXPECT_TRUE(waitForFindOverlayLayer(webView, [](auto& layer) {
                return isShownAfterFadingIn(layer) && !layer.tileContentsScales.isEmpty() && std::ranges::all_of(layer.tileContentsScales, [](CGFloat scale) {
                    return scale == 2;
                });
            }));
            EXPECT_TRUE(Util::waitFor([&] {
                return showsHoles(webView, matchRects);
            }));
            if (childHasOwnProcess) {
                EXPECT_TRUE(Util::waitFor([&] {
                    return hasRemoteChildOrigin(webView, mainFrameID, childFrameID, CGPointMake(20, 49));
                }));
            }
            if (!reference.isNull()) {
                EXPECT_TRUE(Util::waitFor([&] {
                    return findOverlayHoleRects(webView) == reference;
                }, 30));
            }
            [webView waitForNextPresentationUpdate];
            return findOverlayHoleRects(webView);
        } };

        auto holeRects { countAndWaitForHoles(1) };
        if (!reference.isNull())
            EXPECT_WK_STREQ(reference, holeRects);

        {
            std::optional<StoppedProcess> stoppedChild;
            if (childHasOwnProcess)
                stoppedChild.emplace(processIdentifier(webView, { 0 }));
            NSUInteger mainFrameReceivedCount { receivedFindOverlayDataCount(webView, mainFrameID) };
            [webView _findString:@"rebuildzz" options:overlayFindOptions maxCount:1000];
            if (stoppedChild) {
                EXPECT_TRUE(Util::waitFor([&] {
                    return receivedFindOverlayDataCount(webView, mainFrameID) > mainFrameReceivedCount;
                }));
                EXPECT_EQ([findDelegate callbackCount], 0u);
                EXPECT_TRUE(isShownAfterFadingIn(findOverlayLayerStates(webView)[0]));
            }
        }
        EXPECT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_EQ([findDelegate matchCount], 0u);
        EXPECT_TRUE(Util::waitFor([&] {
            return findOverlayLayerStates(webView).isEmpty();
        }));

        return countAndWaitForHoles(2);
    } };

    auto reference { holeRectsAfterFailedFind(SiteIsolation::Off, { }) };
    EXPECT_FALSE(reference.isEmpty());
    if (GetParam() == SiteIsolation::On)
        EXPECT_WK_STREQ(reference, holeRectsAfterFailedFind(SiteIsolation::On, reference));
}

TEST_P(FindOverlay, ChildFrameHolesKeepLayoutRoundingAfterMainFrameMiss)
{
    static constexpr auto countFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay) };
    auto mainMarkup { makeString(matchStyle, "<iframe src='https://b.com/child' style='position: absolute; left: 20.3px; top: 49.3px; width: 400px; height: 300px; border: none'></iframe>"_s) };
    auto childMarkup { makeString(matchStyle, "<p style='left: 20px; top: 20px'>rebuild</p><p style='left: 20px; top: 80px'>rebuild it</p>"_s) };

    auto holeRectsAfterFindStringMatches { [&mainMarkup, &childMarkup](SiteIsolation siteIsolation, const String& reference) {
        RetainPtr configuration { configurationWithFindOverlayInUIProcess(true) };
        FindTestPage page { "/main"_s, siteIsolation, configuration, htmlResources({ { "/main"_s, mainMarkup }, { "/child"_s, childMarkup } }) };
        TestWKWebView *webView { page.webView() };
        [webView _setUsePlatformFindUI:NO];
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        bool childHasOwnProcess { hasOwnProcess(webView, { 0 }) };
        EXPECT_EQ(childHasOwnProcess, siteIsolation == SiteIsolation::On);
        auto mainFrameID { frameIdentifier(webView, { }) };
        auto childFrameID { frameIdentifier(webView, { 0 }) };
        auto matchRects { unselectedMatchRects(webView, @"rebuild", { { 0 } }) };
        EXPECT_EQ(matchRects.size(), 2u);
        [webView _setOverrideDeviceScaleFactor:2];
        [webView waitForNextPresentationUpdate];

        [webView _countStringMatches:@"rebuild" options:countFindOptions maxCount:1000];
        EXPECT_TRUE(Util::waitFor([&] {
            return [findDelegate countCallbackCount] >= 1;
        }));
        if (childHasOwnProcess) {
            EXPECT_TRUE(Util::waitFor([&] {
                return hasRemoteChildOrigin(webView, mainFrameID, childFrameID, CGPointMake(20, 49));
            }));
        }

        // The child frame's match after the main frame's miss makes the UI process clear the rects of the main frame's process.
        bool didFindMatches { false };
        {
            std::optional<StoppedProcess> stoppedChild;
            if (childHasOwnProcess)
                stoppedChild.emplace(processIdentifier(webView, { 0 }));
            [webView findMatchesForString:@"rebuild" relativeToMatch:nil findOptions:noTextFinderOptions maxResults:NSUIntegerMax resultCollector:makeBlockPtr([&](NSArray *, BOOL) {
                didFindMatches = true;
            }).get()];
            [webView objectByEvaluatingJavaScript:@"true"];
        }
        Util::run(&didFindMatches);

        EXPECT_TRUE(waitForFindOverlayLayer(webView, [](auto& layer) {
            return isShownAfterFadingIn(layer) && !layer.tileContentsScales.isEmpty() && std::ranges::all_of(layer.tileContentsScales, [](CGFloat scale) {
                return scale == 2;
            });
        }));
        EXPECT_TRUE(Util::waitFor([&] {
            return showsHoles(webView, matchRects);
        }));
        if (!reference.isNull()) {
            EXPECT_TRUE(Util::waitFor([&] {
                return findOverlayHoleRects(webView) == reference;
            }, 30));
        }
        [webView waitForNextPresentationUpdate];
        return findOverlayHoleRects(webView);
    } };

    auto reference { holeRectsAfterFindStringMatches(SiteIsolation::Off, { }) };
    EXPECT_FALSE(reference.isEmpty());
    if (GetParam() == SiteIsolation::On)
        EXPECT_WK_STREQ(reference, holeRectsAfterFindStringMatches(SiteIsolation::On, reference));
}

TEST_P(FindOverlay, RotatedChildFrameHolesAreOverItsMatches)
{
    auto mainMarkup { makeString(matchStyle, "<p style='left: 600px; top: 20px'>hello</p>"
        "<iframe src='https://b.com/child' style='position: absolute; left: 100.3px; top: 120.3px; width: 400px; height: 300px; border: 2px solid #545454; transform: rotate(8deg)'></iframe>"_s) };
    auto childMarkup { makeString(matchStyle, "<p style='left: 40px; top: 40px'>hello</p><p style='left: 200px; top: 200px'>hello</p>"_s) };
    FindTestPage page { "/main"_s, GetParam(), configurationWithFindOverlayInUIProcess(true), htmlResources({ { "/main"_s, mainMarkup }, { "/child"_s, childMarkup } }) };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    // The iframe rotates about the center of its border box.
    auto rotatedMatchCenters { WTF::map(Vector<unsigned> { 0, 1 }, [&](unsigned occurrence) {
        CGRect rect { textRectInView(webView, { 0 }, @"hello", occurrence) };
        CGPoint childOrigin { contentOriginInView(webView, { 0 }) };
        NSArray<NSNumber *> *center { [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"(() => {"
            "    const iframe = document.querySelector('iframe');"
            "    const box = iframe.getBoundingClientRect();"
            "    const style = getComputedStyle(iframe);"
            "    const angle = 8 * Math.PI / 180;"
            "    const x = parseFloat(style.borderLeftWidth) + %f - iframe.offsetWidth / 2;"
            "    const y = parseFloat(style.borderTopWidth) + %f - iframe.offsetHeight / 2;"
            "    return [box.left + box.width / 2 + x * Math.cos(angle) - y * Math.sin(angle), box.top + box.height / 2 + x * Math.sin(angle) + y * Math.cos(angle)];"
            "})()", CGRectGetMidX(rect) - childOrigin.x, CGRectGetMidY(rect) - childOrigin.y]] };
        return CGPointMake(center[0].doubleValue, center[1].doubleValue);
    }) };

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], 3u);
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));

    for (auto center : rotatedMatchCenters) {
        SCOPED_TRACE(makeString('(', center.x, ", "_s, center.y, ')'));
        EXPECT_TRUE(Util::waitFor([&] {
            WindowCapture capture { webView };
            int dimAboveMatch { capture.red(CGPointMake(center.x, center.y - 30)) };
            return capture.maximumRed(CGRectMake(center.x - 3, center.y - 3, 6, 6)) >= 250 && std::abs(dimAboveMatch - dimOverWhite) <= 6;
        }));
    }
}

TEST_P(FindOverlay, ChildInScrolledContainerIsDimmedOnce)
{
    auto mainMarkup { makeString(matchStyle, "<style>#scroller { position: absolute; left: 100px; top: 100px; width: 400px; height: 300px; overflow: auto; background: white }</style>"
        "<p style='left: 20px; top: 20px'>hello</p>"
        "<div id='scroller'><div style='height: 250px'></div>"
        "<iframe src='https://b.com/child' style='display: block; width: 360px; height: 200px; border: none'></iframe>"
        "<div style='height: 600px'></div></div>"_s) };
    auto childMarkup { makeString(matchStyle, "<p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 150px'>hello</p>"_s) };
    FindTestPage page { "/main"_s, GetParam(), configurationWithFindOverlayInUIProcess(true), htmlResources({ { "/main"_s, mainMarkup }, { "/child"_s, childMarkup } }) };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));

    Vector<CGPoint> dimPoints { mainDimPoint, { 50, 300 }, { 300, 500 }, { 300, 50 }, { 600, 250 }, { 450, 130 }, { 300, 380 } };
    for (auto [scrollTop, visibleChildMatch] : { std::pair<int, std::optional<unsigned>> { 0, 0 }, { 350, 1 }, { 750, std::nullopt } }) {
        SCOPED_TRACE(scrollTop);
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"document.getElementById('scroller').scrollTop = %d", scrollTop]];
        [webView waitForNextPresentationUpdate];
        std::optional<CGRect> visibleChildMatchRect;
        if (visibleChildMatch)
            visibleChildMatchRect = textRectInView(webView, { 0 }, @"hello", *visibleChildMatch);

        auto values { stableRedValues(webView, dimPoints) };
        ASSERT_EQ(values.size(), dimPoints.size());
        for (size_t i = 0; i < dimPoints.size(); ++i)
            EXPECT_NEAR(values[i], dimOverWhite, 4) << "at (" << dimPoints[i].x << ", " << dimPoints[i].y << ")";
        if (visibleChildMatchRect) {
            EXPECT_TRUE(Util::waitFor([&] {
                return WindowCapture { webView }.showsHole(*visibleChildMatchRect);
            }));
        }
    }
}

TEST_P(FindOverlay, OverlayStaysWhenLayerTreeMirrorAttaches)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s));

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));

    RetainPtr<CALayer> mirrorLayer;
    bool didAttach { false };
    [webView _enableMirrorLayerTreeForTesting:makeBlockPtr([&mirrorLayer, &didAttach](CALayer *layer) {
        mirrorLayer = layer;
        didAttach = true;
    }).get()];
    Util::run(&didAttach);
    ASSERT_NOT_NULL(mirrorLayer.get());

    auto layers { findOverlayLayerStates(webView) };
    ASSERT_EQ(layers.size(), 1u);
    EXPECT_TRUE(isShownAfterFadingIn(layers[0]));

    [webView _disableMirrorLayerTreeForTesting];
}

TEST_P(FindOverlay, TileSurfacesAreVolatileOnlyAfterProcessSuspension)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s));
    CGRect mainMatchRect { textRectInView(webView, { }, @"hello", 1) };
    static constexpr CGPoint pointInMainMatchTile { 100, 30 };

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_TRUE(waitForFindOverlayLayer(webView, [](auto& layer) {
        return isShownAfterFadingIn(layer) && layer.tileContentsByteCount;
    }));
    settledFindOverlayStatistics(webView);
    auto surfaces { paintedTileSurfaces(webView) };
    ASSERT_FALSE(surfaces.isEmpty());

    // The web process makes back buffers volatile 1 second after the last display.
    [webView setVisibility:NO];
    Util::runFor(1.5_s);
    EXPECT_EQ(volatileSurfaceCount(surfaces), 0u);

    [webView _setFindOverlayHoldsRasterResultsForTesting:YES];
    [webView setVisibility:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(mainMatchRect);
    }));
    EXPECT_EQ(volatileSurfaceCount(surfaces), 0u);
    [webView _setFindOverlayHoldsRasterResultsForTesting:NO];
    settledFindOverlayStatistics(webView);
    surfaces = paintedTileSurfaces(webView);
    ASSERT_FALSE(surfaces.isEmpty());

    [webView setVisibility:NO];
    __block bool didPrepareToSuspend { false };
    [webView _processWillSuspendForTesting:^{
        didPrepareToSuspend = true;
    }];
    Util::run(&didPrepareToSuspend);
    EXPECT_TRUE(Util::waitFor([&] {
        return volatileSurfaceCount(surfaces) == surfaces.size();
    }));
    for (auto& surface : surfaces)
        IOSurfaceSetPurgeable(surface.get(), kIOSurfacePurgeableEmpty, nullptr);

    [webView _setFindOverlayHoldsRasterResultsForTesting:YES];
    [webView _processDidResumeForTesting];
    [webView setVisibility:YES];
    [webView waitForNextPresentationUpdate];
    auto values { stableRedValues(webView, { pointInMainMatchTile }) };
    ASSERT_EQ(values.size(), 1u);
    EXPECT_NEAR(values[0], dimOverWhite, 2);
    EXPECT_FALSE(WindowCapture { webView }.showsHole(mainMatchRect));

    [webView _setFindOverlayHoldsRasterResultsForTesting:NO];
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(mainMatchRect);
    }));
}

TEST_P(FindOverlay, OverlayPaintsWhileViewIsHidden)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s));
    CGRect mainMatchRect { textRectInView(webView, { }, @"hello", 1) };

    [webView setVisibility:NO];
    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_TRUE(waitForFindOverlayLayer(webView, [](auto& layer) {
        return isShownAfterFadingIn(layer) && layer.tileContentsByteCount;
    }));
    findOverlayStatistics(webView);

    [webView _setFindOverlayHoldsRasterResultsForTesting:YES];
    [webView setVisibility:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(mainMatchRect);
    }));
    auto values { stableRedValues(webView, { mainDimPoint }) };
    ASSERT_EQ(values.size(), 1u);
    EXPECT_NEAR(values[0], dimOverWhite, 2);
    [webView _setFindOverlayHoldsRasterResultsForTesting:NO];
    settledFindOverlayStatistics(webView);

    [webView setVisibility:NO];
    [webView objectByEvaluatingJavaScript:@"document.querySelectorAll('p')[1].style.top = '100px'; true"];
    CGRect movedMatchRect { textRectInView(webView, { }, @"hello", 1) };
    CGPoint movedMatchCenter { CGPointMake(CGRectGetMidX(movedMatchRect), CGRectGetMidY(movedMatchRect)) };
    EXPECT_TRUE(Util::waitFor([&] {
        for (NSValue *value in [webView _findOverlayHoleRectsForTesting]) {
            if (CGRectContainsPoint(value.rectValue, movedMatchCenter))
                return true;
        }
        return false;
    }));
    findOverlayStatistics(webView);

    [webView _setFindOverlayHoldsRasterResultsForTesting:YES];
    [webView setVisibility:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        WindowCapture capture { webView };
        return capture.showsHole(movedMatchRect) && !capture.showsHole(mainMatchRect);
    }));
    [webView _setFindOverlayHoldsRasterResultsForTesting:NO];
}

TEST_P(FindOverlay, OverlayDoesNotPaintWhilePageContentIsHidden)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s));
    CGRect mainMatchRect { scaledRect(textRectInView(webView, { }, @"hello", 1), 2) };
    setMagnification(webView, 2);

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    auto before { settledFindOverlayStatistics(webView) };

    [webView setVisibility:NO];
    __block bool didPrepareToSuspend { false };
    [webView _processWillSuspendForTesting:^{
        didPrepareToSuspend = true;
    }];
    Util::run(&didPrepareToSuspend);
    auto after { findOverlayStatistics(webView) };
    EXPECT_EQ(after.rasterCount, before.rasterCount);
    EXPECT_EQ(after.rasterScale, before.rasterScale);

    [webView _processDidResumeForTesting];
    [webView setVisibility:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(mainMatchRect);
    }));
}

TEST_P(FindOverlay, TileSurfacesAreReleased)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s));

    @autoreleasepool {
        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        settledFindOverlayStatistics(webView);
    }
    auto surfaces { paintedTileSurfaces(webView) };
    EXPECT_FALSE(surfaces.isEmpty());

    @autoreleasepool {
        setMagnification(webView, 2);
        settledFindOverlayStatistics(webView);
    }
    EXPECT_TRUE(waitForSurfacesToBeReleased(surfaces));

    surfaces = paintedTileSurfaces(webView);
    EXPECT_FALSE(surfaces.isEmpty());
    @autoreleasepool {
        [webView _hideFindUI];
    }
    EXPECT_TRUE(waitForSurfacesToBeReleased(surfaces));
}

TEST_P(FindOverlay, ViewLeavingWindowDuringFadeOutReleasesTiles)
{
    loadPage(FindTestFixtures::singleFrame(gridPageMarkup({ { .columns = 65, .rows = 40 } })), findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];

    [webView _findString:@"q" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_GT(settledFindOverlayStatistics(webView).paintedTiles, 1u);

    RetainPtr superview { [webView superview] };
    [webView _hideFindUI];
    [webView removeFromSuperview];
    Util::runFor(0.5_s);
    [superview addSubview:webView];
    [webView waitForNextPresentationUpdate];

    auto statistics { findOverlayStatistics(webView) };
    EXPECT_EQ(statistics.paintedTiles, 0u);
    EXPECT_EQ(statistics.backingBytes, 0u);
    EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());

    [webView _findString:@"q" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    EXPECT_TRUE(Util::waitFor([&] {
        return findOverlayStatistics(webView).paintedTiles > 1;
    }));
}

TEST_P(FindOverlay, TileCountDoesNotDependOnMatchCount)
{
    static constexpr unsigned columns { 50 };
    static constexpr CGFloat deviceScale { 2 };
    Vector<OverlayStatistics> statisticsPerMatchCount;
    for (auto [columnStep, rowStep, matchCount] : { std::tuple { 1u, 1u, 2000u }, std::tuple { 5u, 2u, 200u } }) {
        SCOPED_TRACE(matchCount);
        FindTestPage page { FindTestFixtures::singleFrame(gridPageMarkup({ { .columns = columns, .rows = 40, .columnStep = columnStep, .rowStep = rowStep } })), GetParam(), findOverlayConfiguration() };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        [webView _setOverrideDeviceScaleFactor:deviceScale];
        [webView waitForNextPresentationUpdate];
        if (columnStep == 1)
            expectIsolatedGridMatches(webView, { }, columns);

        [webView _findString:@"q" options:overlayFindOptions maxCount:everyMatch];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_EQ([findDelegate matchCount], matchCount);
        auto settled { settledFindOverlayStatistics(webView) };

        unsigned coverageTileCount { tileCount([webView bounds], tileSizeInDocument(deviceScale, 1)) };
        EXPECT_LE(settled.tileLayers + settled.dimLayers, coverageTileCount + 4);
        statisticsPerMatchCount.append(settled);
    }
    ASSERT_EQ(statisticsPerMatchCount.size(), 2u);
    EXPECT_GT(statisticsPerMatchCount[0].paintedTiles, 0u);
    EXPECT_EQ(statisticsPerMatchCount[0].paintedTiles, statisticsPerMatchCount[1].paintedTiles);
    EXPECT_EQ(statisticsPerMatchCount[0].backingBytes, statisticsPerMatchCount[1].backingBytes);
}

TEST_P(FindOverlay, BackingStaysWithinBudget)
{
    static constexpr std::array<CGPoint, 4> probeOrigins { CGPoint { 20, 40 }, CGPoint { 150, 120 }, CGPoint { 60, 220 }, CGPoint { 300, 250 } };
    static constexpr CGFloat deviceScale { 2 };
    StringBuilder probes;
    StringBuilder skipCell;
    skipCell.append('[');
    for (auto origin : probeOrigins) {
        probes.append("<p style='left: "_s, origin.x, "px; top: "_s, origin.y, "px'>qqqq</p>"_s);
        skipCell.append('[', origin.x, ", "_s, origin.y, "], "_s);
    }
    skipCell.append("].some(([left, top]) => x > left - 24 && x < left + 64 && y > top - 24 && y < top + 44)"_s);
    loadPage(FindTestFixtures::singleFrame(gridPageMarkup({ { .columns = 65, .rows = 140, .skipCell = skipCell.toString() } }, probes.toString())), findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView waitForNextPresentationUpdate];
    Vector<CGRect> probeRects;
    for (unsigned i = 0; i < probeOrigins.size(); ++i)
        probeRects.append(textRectInView(webView, { }, @"qqqq", i));

    [webView _findString:@"q" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_GT([findDelegate matchCount], 8000u);

    for (CGFloat magnification : { 1., 2. }) {
        SCOPED_TRACE(magnification);
        if (magnification != 1)
            setMagnification(webView, magnification);
        auto statistics { settledFindOverlayStatistics(webView) };
        EXPECT_GT(statistics.paintedTiles, 0u);
        EXPECT_LE(statistics.backingBytes, findOverlayBudgetBytes(webView, deviceScale));
        auto scaledProbeRects { WTF::map(probeRects, [&](auto& rect) {
            return scaledRect(rect, magnification);
        }) };
        EXPECT_TRUE(Util::waitFor([&] {
            return showsHoles(webView, scaledProbeRects);
        }));
    }
}

TEST_P(FindOverlay, ContentSizedWebViewPaintsOnlyItsExposedRect)
{
    static constexpr CGFloat deviceScale { 2 };
    static constexpr CGFloat contentHeight { 12000 };
    static constexpr int matchStep { 250 };
    StringBuilder body;
    body.append("<style>body { margin: 0; background: white } p { position: absolute; margin: 0; font: 16px/20px Menlo }</style>"_s);
    for (int top = 20; top < contentHeight; top += matchStep) {
        for (int left : { 20, 280, 540 })
            body.append("<p style='left: "_s, left, "px; top: "_s, top, "px'>hello</p>"_s);
    }
    loadPage(FindTestFixtures::singleFrame(body.toString()), findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    CGSize windowSize { [webView frame].size };

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], 144u);

    for (CGFloat exposedTop : { 0., 6000. }) {
        SCOPED_TRACE(exposedTop);
        [webView setFrame:NSMakeRect(0, windowSize.height - contentHeight + exposedTop, windowSize.width, contentHeight)];
        [webView _setClipsToVisibleRect:YES];
        [webView waitForNextPresentationUpdate];
        CGRect exposedRect { [webView visibleRect] };
        EXPECT_EQ(CGRectGetMinY(exposedRect), exposedTop);
        EXPECT_EQ(CGRectGetHeight(exposedRect), windowSize.height);

        CGRect exposedMatchRect { textRectInView(webView, { }, @"hello", 3 * (static_cast<unsigned>(exposedTop / matchStep) + 1)) };
        EXPECT_TRUE(Util::waitFor([&] {
            return WindowCapture { webView }.showsHole(exposedMatchRect);
        }));
        auto statistics { settledFindOverlayStatistics(webView) };
        CGFloat tileSize { tileSizeInDocument(deviceScale, 1) };
        EXPECT_LE(statistics.tileLayers, tileCount(CGRectInset(exposedRect, 0, -tileSize), tileSize));
        EXPECT_LE(statistics.backingBytes, static_cast<uint64_t>(2 * CGRectGetWidth(exposedRect) * CGRectGetHeight(exposedRect) * deviceScale * deviceScale * 4));
    }
}

TEST_P(FindOverlay, UnchangedCommitsSkipUpdates)
{
    static constexpr uint64_t maximumLayerQueriesPerRootUnderLock { 24 };
    // The pulse animation causes a layer tree commit at every rendering update without changing what the overlay draws.
    auto animationMarkup { "<style>@keyframes pulse { from { background: red } to { background: blue } } .pulsing { animation: pulse 100ms infinite alternate }</style>"
        "<div id='pulse' style='position: absolute; left: 300px; top: 20px; width: 20px; height: 20px'></div>"_s };
    Vector<double> layerQueriesPerUpdate;
    for (auto [columnStep, rowStep, matchCount] : { std::tuple { 1u, 1u, 200u }, std::tuple { 5u, 5u, 8u } }) {
        SCOPED_TRACE(matchCount);
        MatchGrid grid { .origin = { 20, 20 }, .columns = 10, .rows = 10, .columnStep = columnStep, .rowStep = rowStep };
        FrameSpec root {
            .body = gridPageMarkup({ grid }, animationMarkup),
            .children = { { .host = "b.com"_s, .body = gridPageMarkup({ grid }, animationMarkup), .iframeAttributes = "style='position: absolute; left: 400px; top: 150px; width: 380px; height: 300px; border: none'"_s } },
        };
        loadPage(root, findOverlayConfiguration());
        uint64_t rootCount { hasOwnProcess(webView, { 0 }) ? 2u : 1u };
        if (GetParam() == SiteIsolation::On)
            ASSERT_EQ(rootCount, 2u);

        [webView _findString:@"q" options:overlayFindOptions maxCount:everyMatch];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_EQ([findDelegate matchCount], matchCount);
        auto before { settledFindOverlayStatistics(webView) };

        for (auto& path : { Vector<unsigned> { }, Vector<unsigned> { 0 } })
            [webView objectByEvaluatingJavaScript:@"document.getElementById('pulse').className = 'pulsing'; true" inFrame:frameInfo(webView, path).get()];
        for (unsigned i = 0; i < 20; ++i)
            [webView waitForNextPresentationUpdate];

        auto after { findOverlayStatistics(webView) };
        uint64_t updateCount { after.updatesUnderLock() - before.updatesUnderLock() };
        ASSERT_GT(updateCount, 0u);
        EXPECT_GE(after.skippedUpdates - before.skippedUpdates, 10u);
        EXPECT_EQ(after.mappingPasses, before.mappingPasses);
        EXPECT_EQ(after.rasterCount, before.rasterCount);
        uint64_t layerQueries { after.layerQueriesUnderLock - before.layerQueriesUnderLock };
        EXPECT_LE(layerQueries, updateCount * rootCount * maximumLayerQueriesPerRootUnderLock);
        layerQueriesPerUpdate.append(static_cast<double>(layerQueries) / updateCount);
    }
    ASSERT_EQ(layerQueriesPerUpdate.size(), 2u);
    EXPECT_GT(layerQueriesPerUpdate[1], 0);
    EXPECT_DOUBLE_EQ(layerQueriesPerUpdate[0], layerQueriesPerUpdate[1]);
}

TEST_P(FindOverlay, MainFrameScrollWithinVisibleTilesDoesNotRasterize)
{
    static constexpr CGFloat deviceScale { 2 };
    static constexpr unsigned columns { 12 };
    MatchGrid grid { .origin = { 16, 16 }, .columns = columns, .rows = 62, .cellSize = { 64, 64 }, .font = "8px Menlo"_s, .token = "qx"_s };
    loadPage(FindTestFixtures::singleFrame(gridPageMarkup({ grid }, "<div style='position: absolute; top: 0; width: 1px; height: 4000px'></div>"_s)), findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView waitForNextPresentationUpdate];

    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], columns * 62);
    auto before { settledFindOverlayStatistics(webView) };

    CGFloat tileSize { tileSizeInDocument(deviceScale, 1) };
    CGFloat viewHeight { CGRectGetHeight([webView bounds]) };
    CGFloat maximumScrollWithinVisibleTiles { (std::floor((viewHeight - 0.001) / tileSize) + 1) * tileSize - viewHeight };
    ASSERT_GT(maximumScrollWithinVisibleTiles, 20);

    CGPoint pointInWindow { [webView convertPoint:CGPointMake(400, 300) toView:nil] };
    for (unsigned i = 0; i < 3; ++i)
        [webView wheelEventAtPoint:pointInWindow wheelDelta:CGSizeMake(0, -5)];
    double wheelScrollY { 0 };
    double previousScrollY { -1 };
    EXPECT_TRUE(Util::waitFor([&] {
        previousScrollY = std::exchange(wheelScrollY, scrollY(webView, { }));
        return wheelScrollY > 0 && wheelScrollY == previousScrollY;
    }));
    ASSERT_LE(wheelScrollY, maximumScrollWithinVisibleTiles);
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(findOverlayStatistics(webView).rasterCount, before.rasterCount);

    CGFloat scrollYWithinVisibleTiles { std::floor(maximumScrollWithinVisibleTiles) };
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"scrollTo(0, %f); true", scrollYWithinVisibleTiles]];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(findOverlayStatistics(webView).rasterCount, before.rasterCount);
}

TEST_P(FindOverlay, ScrollIntoCoverageShowsHolesAtOnce)
{
    static constexpr CGFloat deviceScale { 2 };
    static constexpr unsigned columns { 12 };
    MatchGrid grid { .origin = { 16, 16 }, .columns = columns, .rows = 62, .cellSize = { 64, 64 }, .font = "8px Menlo"_s, .token = "qx"_s };
    loadPage(FindTestFixtures::singleFrame(gridPageMarkup({ grid }, "<div style='position: absolute; top: 0; width: 1px; height: 4000px'></div>"_s)), findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView waitForNextPresentationUpdate];

    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    settledFindOverlayStatistics(webView);

    // The match is in tile row 3, the first tile row below the visible tiles.
    CGFloat tileSize { tileSizeInDocument(deviceScale, 1) };
    unsigned matchRow { static_cast<unsigned>(std::ceil((3 * tileSize - grid.origin.y) / grid.cellSize.height)) };
    [webView _setFindOverlayHoldsRasterResultsForTesting:YES];
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"scrollTo(0, %f); true", tileSize]];
    [webView waitForNextPresentationUpdate];
    CGRect matchRect { textRectInView(webView, { }, @"qx", matchRow * columns + 1) };
    ASSERT_LT(CGRectGetMaxY(matchRect), CGRectGetHeight([webView bounds]));
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(matchRect);
    }));
    [webView _setFindOverlayHoldsRasterResultsForTesting:NO];
}

TEST_P(FindOverlay, HolesStayWhileNewScaleIsPainted)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s), findOverlayConfiguration());
    CGRect mainMatchRect { scaledRect(textRectInView(webView, { }, @"hello", 1), 2) };

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    settledFindOverlayStatistics(webView);

    [webView _setFindOverlayHoldsRasterResultsForTesting:YES];
    setMagnification(webView, 2);
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(mainMatchRect);
    }));
    [webView _setFindOverlayHoldsRasterResultsForTesting:NO];
}

TEST_P(FindOverlay, FindNextDoesNotRasterize)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s), findOverlayConfiguration());
    RetainPtr childFrame { frameInfo(webView, { 0 }) };

    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    auto before { settledFindOverlayStatistics(webView) };
    EXPECT_GT(before.paintedTiles, 0u);

    for (NSUInteger step = 2; step <= 5; ++step) {
        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), step));
    }
    [webView objectByEvaluatingJavaScript:@"true" inFrame:childFrame.get()];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(findOverlayStatistics(webView).rasterCount, before.rasterCount);
}

TEST_P(FindOverlay, InsertingOneMatchRasterizesOnlyItsTiles)
{
    // The block has more than 20 match rects so that the painter draws each rect separately.
    static constexpr CGFloat deviceScale { 2 };
    auto body { "<style>body { margin: 0; background: white } .block { position: absolute; margin: 0; font: 11px/12px Menlo; white-space: pre }</style>"
        "<div class='block' style='left: 100px; top: 100px'><script>document.currentScript.parentElement.textContent = Array(30).fill('qx'.repeat(40)).join('\\n')</script></div>"_s };
    loadPage(FindTestFixtures::singleFrame(body), findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView waitForNextPresentationUpdate];

    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], 1200u);
    auto before { settledFindOverlayStatistics(webView) };

    [webView objectByEvaluatingJavaScript:@"document.body.insertAdjacentHTML('beforeend', \"<p class='block' style='left: 80px; top: 85px'>qx</p>\"); true"];
    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    EXPECT_EQ([findDelegate matchCount], 1201u);
    CGRect insertedMatchRect { textRectInView(webView, { }, @"qx", 1200) };
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.maximumRed(CGRectInset(insertedMatchRect, 1, 1)) >= 250;
    }));
    [webView waitForNextPresentationUpdate];

    auto after { findOverlayStatistics(webView) };
    unsigned insertedMatchTileCount { tileCount(CGRectInset(insertedMatchRect, -holeDecorationOutset, -holeDecorationOutset), tileSizeInDocument(deviceScale, 1)) };
    EXPECT_EQ(insertedMatchTileCount, 1u);
    EXPECT_GE(after.rasterCount - before.rasterCount, 1u);
    EXPECT_LE(after.rasterCount - before.rasterCount, insertedMatchTileCount);
}

// Checks that moving a match repaints only the tiles the match meets and that the new rasters show together in one
// transaction. Holding the rasters until the overlay is idle lets the test release them all at once.
void FindOverlay::checkMovedHoleShowsOnceItsTilesArePainted(int matchLeft, size_t movedMatchTileCount)
{
    FrameSpec root {
        .body = makeString(matchStyle, "<p style='left: 600px; top: 200px'>hello</p><p id='moved' style='left: "_s, matchLeft, "px; top: 40px'>hello</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = makeString(matchStyle, "<p style='left: 20px; top: 20px'>hello</p>"_s),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 300px; width: 400px; height: 200px; border: none'"_s,
        } },
    };
    loadPage(root, findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    settledFindOverlayStatistics(webView);

    [webView _setFindOverlayHoldsRasterResultsForTesting:YES];
    [webView objectByEvaluatingJavaScript:@"document.getElementById('moved').style.top = '100px'; true"];
    CGRect movedMatchRect { textRectInView(webView, { }, @"hello", 1) };
    CGPoint movedMatchCenter { CGPointMake(CGRectGetMidX(movedMatchRect), CGRectGetMidY(movedMatchRect)) };
    EXPECT_TRUE(Util::waitFor([this, movedMatchCenter] {
        for (NSValue *value in [webView _findOverlayHoleRectsForTesting]) {
            if (CGRectContainsPoint(value.rectValue, movedMatchCenter))
                return true;
        }
        return false;
    }));

    // A statistics reply that comes at once means the overlay is idle, so every raster in flight is held.
    bool didRelease { false };
    EXPECT_TRUE(Util::waitFor([this, movedMatchTileCount, &didRelease] {
        auto isCurrentCall { Box<bool>::create(true) };
        auto isIdle { Box<bool>::create(false) };
        [webView _findOverlayStatisticsForTesting:makeBlockPtr([isCurrentCall, isIdle](NSDictionary<NSString *, NSNumber *> *) {
            *isIdle = *isCurrentCall;
        }).get()];
        *isCurrentCall = false;
        if (!*isIdle)
            return false;

        auto surfaces { paintedTileSurfaces(webView) };
        [webView _setFindOverlayHoldsRasterResultsForTesting:NO];
        didRelease = true;
        [CATransaction flush];
        auto newSurfaces { paintedTileSurfaces(webView) };
        newSurfaces.removeAllMatching([&surfaces](auto& surface) {
            return surfaces.contains(surface);
        });
        EXPECT_EQ(newSurfaces.size(), movedMatchTileCount);
        return true;
    }));
    if (!didRelease)
        [webView _setFindOverlayHoldsRasterResultsForTesting:NO];
    EXPECT_TRUE(Util::waitFor([this, movedMatchRect] {
        return WindowCapture { webView }.showsHole(movedMatchRect);
    }));
}

TEST_P(FindOverlay, MovedHoleShowsOnceItsTileIsPainted)
{
    checkMovedHoleShowsOnceItsTilesArePainted(40, 1);
}

// At device scale 2 a tile is 256 points wide, so the match straddles the seam between the first two tiles.
TEST_P(FindOverlay, MovedHoleAcrossTileSeamShowsInBothTilesAtOnce)
{
    checkMovedHoleShowsOnceItsTilesArePainted(232, 2);
}

TEST_P(FindOverlay, SetMagnificationRasterizesOncePerScale)
{
    static constexpr CGFloat deviceScale { 2 };
    loadPage(mainAndChildFrame("hello"_s, "hello"_s), findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView setAllowsMagnification:YES];
    [webView waitForNextPresentationUpdate];

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    auto previous { settledFindOverlayStatistics(webView) };
    EXPECT_NEAR(previous.rasterScale, deviceScale, 0.01);

    for (CGFloat magnification : { 2., 1. }) {
        SCOPED_TRACE(magnification);
        CGFloat contentsScale { deviceScale * magnification };
        [webView setMagnification:magnification centeredAtPoint:CGPointZero];

        size_t sampleCount { 0 };
        bool isDrawnAtNewScale { false };
        auto deadline { MonotonicTime::now() + 10_s };
        while (!isDrawnAtNewScale && MonotonicTime::now() < deadline) {
            @autoreleasepool {
                auto layers { findOverlayLayerStates(webView) };
                if (layers.size() == 1) {
                    ++sampleCount;
                    auto scales { distinctTileContentsScales(layers[0]) };
                    EXPECT_LE(scales.size(), 1u) << "sample " << sampleCount;
                    for (auto value : windowRedValues(webView, { mainDimPoint, childDimPoint }))
                        EXPECT_NEAR(value, dimOverWhite, 4) << "sample " << sampleCount;
                    isDrawnAtNewScale = scales.size() == 1 && scales[0] == contentsScale;
                }
            }
            if (!isDrawnAtNewScale)
                [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.001]];
        }
        EXPECT_TRUE(isDrawnAtNewScale);

        [webView waitForNextPresentationUpdate];
        auto statistics { findOverlayStatistics(webView) };
        EXPECT_NEAR(statistics.rasterScale, contentsScale, 0.01);
        EXPECT_GT(statistics.paintedTiles, 0u);
        EXPECT_EQ(statistics.rasterCount - previous.rasterCount, statistics.paintedTiles);
        previous = statistics;
    }
}

TEST_P(FindOverlay, PinchRasterizesOnlyAfterGesture)
{
    static constexpr CGFloat deviceScale { 2 };
    loadPage(mainAndChildFrame("hello"_s, "hello"_s), findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView setAllowsMagnification:YES];
    [webView waitForNextPresentationUpdate];

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    settledFindOverlayStatistics(webView);

    magnify(webView, NSEventPhaseBegan, 0);
    auto atGestureBegin { findOverlayStatistics(webView) };
    for (unsigned i = 0; i < 26; ++i)
        magnify(webView, NSEventPhaseChanged, 0.025);
    auto beforeGestureEnd { findOverlayStatistics(webView) };
    EXPECT_EQ(beforeGestureEnd.rasterCount, atGestureBegin.rasterCount);
    magnify(webView, NSEventPhaseEnded, 0);

    CGFloat magnification { 0 };
    CGFloat previousMagnification { -1 };
    EXPECT_TRUE(Util::waitFor([&] {
        [webView waitForNextPresentationUpdate];
        previousMagnification = std::exchange(magnification, [webView magnification]);
        return magnification == previousMagnification;
    }));
    EXPECT_GT(magnification, 1.5);
    CGFloat contentsScale { deviceScale * magnification };
    EXPECT_TRUE(waitForFindOverlayLayer(webView, [&](auto& layer) {
        auto scales { distinctTileContentsScales(layer) };
        return scales.size() == 1 && std::abs(scales[0] - contentsScale) < 0.01;
    }));
    [webView waitForNextPresentationUpdate];
    auto afterGesture { findOverlayStatistics(webView) };
    EXPECT_NEAR(afterGesture.rasterScale, contentsScale, 0.01);
    EXPECT_GT(afterGesture.paintedTiles, 0u);
    // A tile can be painted more than once after the gesture.
    EXPECT_GE(afterGesture.rasterCount - beforeGestureEnd.rasterCount, afterGesture.paintedTiles);
}

TEST_P(FindOverlay, HideDropsPendingRasters)
{
    FindTestPage page { FindTestFixtures::singleFrame(gridPageMarkup({ { .columns = 65, .rows = 140 } })), GetParam(), findOverlayConfiguration() };
    TestWKWebView *webView { page.webView() };
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];

    [webView _setFindOverlayHoldsRasterResultsForTesting:YES];
    [webView _findString:@"q" options:overlayFindOptions maxCount:everyMatch];
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView _findOverlayHoleRectsForTesting].count > 0;
    }));
    [webView _hideFindUI];
    EXPECT_TRUE(Util::waitFor([&] {
        return findOverlayLayerStates(webView).isEmpty();
    }));
    [webView _setFindOverlayHoldsRasterResultsForTesting:NO];

    auto statistics { findOverlayStatistics(webView) };
    EXPECT_GT(statistics.rasterCount, 0u);
    EXPECT_EQ(statistics.droppedRasterResults, statistics.rasterCount);

    auto expectNoTiles { [webView] {
        auto statistics { findOverlayStatistics(webView) };
        EXPECT_EQ(statistics.tileLayers, 0u);
        EXPECT_EQ(statistics.paintedTiles, 0u);
        EXPECT_EQ(statistics.backingBytes, 0u);
    } };
    expectNoTiles();
    for (unsigned i = 0; i < 5; ++i)
        [webView waitForNextPresentationUpdate];
    expectNoTiles();
    EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
}

void FindOverlay::checkScrollBeforeNewScaleIsShownSwapsInNewScale(ScaleChange scaleChange)
{
    loadPage(FindTestFixtures::singleFrame(gridPageMarkup({ { .columns = 60, .rows = 50 } }, "<div style='position: absolute; top: 0; width: 1px; height: 6000px'></div>"_s)), findOverlayConfiguration());
    CGFloat deviceScale { scaleChange == ScaleChange::DeviceScale ? 1. : 2. };
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView setAllowsMagnification:YES];
    [webView waitForNextPresentationUpdate];

    [webView _findString:@"q" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_NEAR(settledFindOverlayStatistics(webView).rasterScale, deviceScale, 0.01);

    // Release only the first rasters at the new scale so that the old tiles stay on screen.
    [webView _setFindOverlayHoldsRasterResultsForTesting:YES];
    CGFloat newScale { 2 };
    if (scaleChange == ScaleChange::DeviceScale)
        [webView _setOverrideDeviceScaleFactor:newScale];
    else {
        [webView setMagnification:1.5 centeredAtPoint:CGPointZero];
        newScale = deviceScale * 1.5;
    }
    [webView waitForNextPresentationUpdate];
    static constexpr uint64_t maximumRasterJobsInFlight { 2 };
    auto waitForHeldRasterResults { [this] {
        uint64_t heldRasterResults { 0 };
        EXPECT_TRUE(Util::waitFor([&] {
            heldRasterResults = findOverlayStatistics(webView).heldRasterResults;
            return heldRasterResults > 0;
        }));
        EXPECT_EQ(heldRasterResults, maximumRasterJobsInFlight);
    } };
    waitForHeldRasterResults();
    [webView _setFindOverlayHoldsRasterResultsForTesting:NO];
    [webView _setFindOverlayHoldsRasterResultsForTesting:YES];
    waitForHeldRasterResults();

    [webView objectByEvaluatingJavaScript:@"scrollTo(0, 4000); true"];
    [webView waitForNextPresentationUpdate];
    [webView _setFindOverlayHoldsRasterResultsForTesting:NO];
    EXPECT_NEAR(settledFindOverlayStatistics(webView).rasterScale, newScale, 0.01);
}

TEST_P(FindOverlay, ScrollBeforeNewDeviceScaleIsShownSwapsInNewScale)
{
    checkScrollBeforeNewScaleIsShownSwapsInNewScale(ScaleChange::DeviceScale);
}

TEST_P(FindOverlay, ScrollBeforeNewMagnificationIsShownSwapsInNewScale)
{
    checkScrollBeforeNewScaleIsShownSwapsInNewScale(ScaleChange::Magnification);
}

// Matches straddle each tile seam at device scales 1 and 2, magnifications 1 and 2, and the web process's 512 point tiles.
void FindOverlay::checkHolesAcrossTileSeamsMatchWebProcessPainter(CGFloat deviceScale, CGFloat magnification) const
{
    StringBuilder body;
    body.append("<style>body { margin: 0; height: 3000px; background: white } p { position: absolute; margin: 0; font: 16px/20px Menlo }</style>"_s);
    for (int y : { 128, 256, 384, 512 }) {
        for (int x : { 128, 256, 384, 512 })
            body.append("<p style='left: "_s, x - 24, "px; top: "_s, y - 10, "px'>hello</p>"_s);
    }
    CGRect rectInView { magnification == 1 ? CGRectMake(96, 110, 456, 424) : CGRectMake(200, 228, 560, 312) };
    expectPaintersMatch(FindTestFixtures::singleFrame(body.toString()), @"hello", rectInView, 1, { .deviceScale = deviceScale, .magnification = magnification });
}

TEST_P(FindOverlay, HolesAcrossTileSeamsMatchWebProcessPainterAtDeviceScale1)
{
    checkHolesAcrossTileSeamsMatchWebProcessPainter(1, 1);
}

TEST_P(FindOverlay, HolesAcrossTileSeamsMatchWebProcessPainterAtDeviceScale2AndMagnification2)
{
    checkHolesAcrossTileSeamsMatchWebProcessPainter(2, 2);
}

// Cover both painter modes: one paint unit has more than 20 rects and another has fewer.
void FindOverlay::checkDensePaintUnitMatchesWebProcessPainter(CGFloat deviceScale, bool acceleratedDrawing) const
{
    StringBuilder body;
    body.append("<style>body { margin: 0; height: 3000px; background: white } p { position: absolute; margin: 0; font: 20px/21px Menlo; white-space: pre }</style>"
        "<p style='left: 40px; top: 40px'><script>document.currentScript.parentElement.textContent = Array.from({ length: 21 }, (_, line) => line % 2 ? 'hello' : 'hellohello').join('\\n')</script></p>"
        "<p style='left: 260px; top: 300px'>hellohellohello\nhello\nhellohello</p>"
        "<p style='left: 540px; top: 300px'>hellohellohello\nhello\nhellohello</p>"_s);
    expectPaintersMatch(FindTestFixtures::singleFrame(body.toString()), @"hello", CGRectMake(30, 30, 736, 466), 2, { .deviceScale = deviceScale }, { acceleratedDrawing });
}

// One test per drawing mode because one test with both comes close to the test timeout in Debug builds.
TEST_P(FindOverlay, DensePaintUnitMatchesWebProcessPainterAtDeviceScale2WithoutAcceleratedDrawing)
{
    checkDensePaintUnitMatchesWebProcessPainter(2, false);
}

TEST_P(FindOverlay, DensePaintUnitMatchesWebProcessPainterAtDeviceScale2WithAcceleratedDrawing)
{
    checkDensePaintUnitMatchesWebProcessPainter(2, true);
}

String FindOverlay::smallDocumentMarkup()
{
    StringBuilder body;
    body.append("<style>body { margin: 0; height: 1800px; background: white } p { position: absolute; margin: 0; font: 20px/21px Menlo; white-space: pre }</style>"_s);
    for (int y : { 100, 1500 }) {
        for (int x : { 60, 480 })
            body.append("<p style='left: "_s, x, "px; top: "_s, y, "px'>hellohellohello\nhello\nhellohello\nhello\nhellohellohello\nhellohello</p>"_s);
    }
    return body.toString();
}

// The document is at most 2048 points tall, so the web process paints one paint unit with more than 20 rects.
void FindOverlay::checkSmallDocumentUsesSinglePaintUnit(CGFloat deviceScale, CGFloat scrollPosition) const
{
    CGRect rectInView { CGRectMake(50, 90 + (scrollPosition ? 300 : 0), 666, 146) };
    expectPaintersMatch(FindTestFixtures::singleFrame(smallDocumentMarkup()), @"hello", rectInView, 2, { .deviceScale = deviceScale, .scrollY = scrollPosition });
}

TEST_P(FindOverlay, SmallDocumentUsesSinglePaintUnitAtDeviceScale1)
{
    checkSmallDocumentUsesSinglePaintUnit(1, 0);
}

TEST_P(FindOverlay, SmallDocumentUsesSinglePaintUnitScrolledAtDeviceScale2)
{
    checkSmallDocumentUsesSinglePaintUnit(2, 1200);
}

TEST_P(FindOverlay, SmallDocumentIsTiledUnderMagnification2MatchesWebProcessPainter)
{
    expectPaintersMatch(FindTestFixtures::singleFrame(smallDocumentMarkup()), @"hello", CGRectMake(100, 180, 400, 290), 2, { .deviceScale = 2, .magnification = 2 });
}

TEST_P(FindOverlay, FastScrollNeverUndims)
{
    MatchGrid grid { .origin = { 100, 50 }, .columns = 1, .rows = 20, .cellSize = { 100, 300 }, .font = "8px Menlo"_s, .token = "qx"_s };
    loadPage(FindTestFixtures::singleFrame(gridPageMarkup({ grid })), findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];

    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    settledFindOverlayStatistics(webView);

    Vector<CGPoint> dimPoints;
    for (CGFloat y = 50; y < 600; y += 100) {
        for (CGFloat x : { 250, 450, 650 })
            dimPoints.append({ x, y });
    }
    // Capture right after each scroll, when holes may be missing but the page must stay dimmed.
    for (CGFloat scrollPosition : { 1800., 3600., 0. }) {
        SCOPED_TRACE(scrollPosition);
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"scrollTo(0, %f); true", scrollPosition]];
        [webView waitForNextPresentationUpdate];
        auto values { windowRedValues(webView, dimPoints) };
        ASSERT_EQ(values.size(), dimPoints.size());
        for (size_t i = 0; i < dimPoints.size(); ++i)
            EXPECT_NEAR(values[i], dimOverWhite, 4) << "at (" << dimPoints[i].x << ", " << dimPoints[i].y << ")";
    }
}

TEST_P(FindOverlay, SelfScrollingFrameHolesAtRestMatchWithoutSiteIsolation)
{
    // At finalScrollPosition, the frame's top edge cuts the matches of the third row.
    static constexpr CGRect cutRectInView { { 104, 136 }, { 300, 40 } };
    static constexpr CGFloat finalScrollPosition { 118 };
    MatchGrid childGrid { .origin = { 20, 20 }, .columns = 3, .rows = 50, .cellSize = { 120, 40 }, .font = "16px Menlo"_s, .token = "qx"_s };
    FrameSpec root {
        .body = makeString(matchStyle, "<p style='left: 600px; top: 40px'>qx</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = gridPageMarkup({ childGrid }, selfScrollingScript),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
        } },
    };

    struct Capture {
        String holeRects;
        Vector<RGB> colors;
    };
    auto captureAtRest { [&root](SiteIsolation siteIsolation, const Capture* reference) {
        RetainPtr configuration { configurationWithFindOverlayInUIProcess(true) };
        setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", siteIsolation == SiteIsolation::On);
        FindTestPage page { root, siteIsolation, configuration };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        [webView _setOverrideDeviceScaleFactor:2];
        [webView waitForNextPresentationUpdate];
        EXPECT_EQ(hasOwnProcess(webView, { 0 }), siteIsolation == SiteIsolation::On);
        RetainPtr childFrame { frameInfo(webView, { 0 }) };

        [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
        EXPECT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_EQ([findDelegate matchCount], 151u);
        settledFindOverlayStatistics(webView);

        startSelfScrolling(webView, childFrame.get());
        EXPECT_TRUE(Util::waitFor([&] {
            return selfScrollStepCount(webView, childFrame.get()) >= 30;
        }));
        if (siteIsolation == SiteIsolation::On) {
            auto moving { waitForFindOverlayStatistics(webView, [](auto& statistics) {
                return statistics.rootPlanes == 1;
            }) };
            EXPECT_EQ(moving.rootPlanes, 1u);
        }
        stopSelfScrolling(webView, childFrame.get());
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"document.scrollingElement.scrollTop = %f; true", finalScrollPosition] inFrame:childFrame.get()];
        EXPECT_EQ(scrollY(webView, { 0 }), finalScrollPosition);

        auto atRest { waitForFindOverlayStatistics(webView, [](auto& statistics) {
            return !statistics.rootPlanes;
        }) };
        EXPECT_EQ(atRest.rootPlanes, 0u);
        EXPECT_EQ(atRest.planePromotions, siteIsolation == SiteIsolation::On ? atRest.planeDemotions : 0u);
        CGRect cutMatchRect { textRectInView(webView, { 0 }, @"qx", 6) };
        EXPECT_LT(CGRectGetMinY(cutMatchRect), 150);
        EXPECT_GT(CGRectGetMaxY(cutMatchRect), 150);

        Capture capture;
        if (reference) {
            EXPECT_TRUE(Util::waitFor([&] {
                return findOverlayHoleRects(webView) == reference->holeRects;
            }));
        }
        [webView waitForNextPresentationUpdate];
        capture.holeRects = findOverlayHoleRects(webView);
        capture.colors = stableDevicePixelColors(webView, cutRectInView, [&](auto& windowCapture) {
            int dimValue { windowCapture.red(mainDimPoint) };
            return dimValue >= dimOverWhite - 4 && dimValue <= dimOverWhite + 4 && windowCapture.maximumRed(CGRectMake(CGRectGetMinX(cutMatchRect) + 1, 151, CGRectGetWidth(cutMatchRect) - 2, CGRectGetMaxY(cutMatchRect) - 152)) >= 250;
        });
        return capture;
    } };

    auto reference { captureAtRest(SiteIsolation::Off, nullptr) };
    EXPECT_FALSE(reference.holeRects.isEmpty());
    ASSERT_FALSE(reference.colors.isEmpty());
    if (GetParam() == SiteIsolation::Off)
        return;

    auto capture { captureAtRest(SiteIsolation::On, &reference) };
    EXPECT_WK_STREQ(reference.holeRects, capture.holeRects);
    ASSERT_EQ(capture.colors.size(), reference.colors.size());
    int largestDifference { 0 };
    for (size_t i = 0; i < reference.colors.size(); ++i) {
        for (size_t channel = 0; channel < 3; ++channel)
            largestDifference = std::max(largestDifference, std::abs(capture.colors[i][channel] - reference.colors[i][channel]));
    }
    EXPECT_LE(largestDifference, 2);
}

class FindOverlayWithSiteIsolation : public FindOverlay { };

INSTANTIATE_TEST_SUITE_P(FindInPage, FindOverlayWithSiteIsolation, testing::Values(SiteIsolation::On), [](auto&) {
    return std::string { "SiteIsolation" };
});

TEST_P(FindOverlayWithSiteIsolation, SelfScrollingCrossSiteFrameMovesPlane)
{
    static constexpr CGFloat deviceScale { 2 };
    static constexpr CGSize childFrameSize { 400, 300 };
    static constexpr CGSize planeTileSize { 512 / deviceScale, 256 / deviceScale };
    MatchGrid childGrid { .origin = { 20, 20 }, .columns = 2, .rows = 60, .cellSize = { 200, 48 }, .font = "8px Menlo"_s, .token = "qx"_s };
    FrameSpec root {
        .body = makeString(matchStyle, "<p style='left: 20px; top: 20px'>qx</p><p style='left: 600px; top: 500px'>qx</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = gridPageMarkup({ childGrid }, selfScrollingScript),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
    loadPage(root, findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView waitForNextPresentationUpdate];
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    // Each match is about 9.6 points wide, so the overlay rounds each hole out to whole points.
    CGRect firstChildMatchRect { textRectInView(webView, { 0 }, @"qx", 0) };
    EXPECT_NE(CGRectGetWidth(firstChildMatchRect), std::round(CGRectGetWidth(firstChildMatchRect)));

    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], 122u);
    auto beforeScrolling { settledFindOverlayStatistics(webView) };
    EXPECT_EQ(beforeScrolling.rootPlanes, 0u);
    CGRect childFrameRect { { 100, 150 }, childFrameSize };
    Vector<CGSize> holeSizes;
    for (NSValue *value in [webView _findOverlayHoleRectsForTesting]) {
        CGRect rect { [value rectValue] };
        if (CGRectContainsRect(CGRectInset(childFrameRect, 1, 1), rect) && !holeSizes.containsIf([&](auto& size) { return CGSizeEqualToSize(size, rect.size); }))
            holeSizes.append(rect.size);
    }
    ASSERT_FALSE(holeSizes.isEmpty());

    startSelfScrolling(webView, childFrame.get());
    auto firstPromotion { waitForFindOverlayStatistics(webView, [](auto& statistics) {
        return statistics.rootPlanes == 1;
    }) };
    NSArray<NSArray<NSValue *> *> *planeHoleRects { [webView _findOverlayRootPlaneHoleRectsForTesting] };
    EXPECT_EQ(firstPromotion.rootPlanes, 1u);
    EXPECT_EQ(planeHoleRects.count, 1u);
    EXPECT_GT([planeHoleRects.firstObject count], 0u);
    for (NSValue *value in planeHoleRects.firstObject) {
        CGRect rect { [value rectValue] };
        EXPECT_TRUE(CGRectEqualToRect(rect, CGRectIntegral(rect))) << "plane hole at (" << rect.origin.x << ", " << rect.origin.y << ", " << rect.size.width << ", " << rect.size.height << ")";
        bool hasMainPlaneHoleSize { holeSizes.containsIf([&](auto& size) {
            return CGSizeEqualToSize(size, rect.size);
        }) };
        EXPECT_TRUE(hasMainPlaneHoleSize) << "plane hole of size " << rect.size.width << " x " << rect.size.height;
    }
    unsigned columnCount { static_cast<unsigned>(std::ceil(childFrameSize.width / planeTileSize.width)) };
    auto lastPlaneRow { [](double scrollPosition) {
        return static_cast<unsigned>(std::floor((childFrameSize.height + scrollPosition - 0.001) / planeTileSize.height));
    } };

    // On a busy machine, the planes can change during a measurement, and a change of planes paints main plane tiles.
    bool didMeasure { false };
    for (unsigned attempt = 0; attempt < 5 && !didMeasure; ++attempt) {
        auto promoted { waitForFindOverlayStatistics(webView, [](auto& statistics) {
            return statistics.rootPlanes == 1;
        }) };
        if (promoted.rootPlanes != 1)
            break;

        double startScrollPosition { scrollY(webView, { 0 }) };
        unsigned startScrollStepCount { selfScrollStepCount(webView, childFrame.get()) };
        auto start { findOverlayStatistics(webView) };
        EXPECT_TRUE(Util::waitFor([&] {
            return selfScrollStepCount(webView, childFrame.get()) >= startScrollStepCount + 60;
        }));
        auto end { findOverlayStatistics(webView) };
        unsigned scrollStepCount { selfScrollStepCount(webView, childFrame.get()) - startScrollStepCount };
        double endScrollPosition { scrollY(webView, { 0 }) };
        if (start.rootPlanes != 1 || end.rootPlanes != 1 || end.planePromotions != start.planePromotions || end.planeDemotions != start.planeDemotions || end.incomingMainPlanes != start.incomingMainPlanes)
            continue;

        didMeasure = true;
        EXPECT_EQ(end.mappingPasses, start.mappingPasses);
        EXPECT_EQ(end.mainPlaneRasterCount(), start.mainPlaneRasterCount());
        EXPECT_LE(end.contentsUpdates - start.contentsUpdates, (15 * scrollStepCount + 59) / 60) << "over " << scrollStepCount << " scroll steps";
        EXPECT_LE(end.rootPlaneRasterCount - start.rootPlaneRasterCount, columnCount * (lastPlaneRow(endScrollPosition) - lastPlaneRow(startScrollPosition)));
    }
    stopSelfScrolling(webView, childFrame.get());
    EXPECT_TRUE(didMeasure);

    auto end { findOverlayStatistics(webView) };
    EXPECT_GT(end.rootPlaneRasterCount, beforeScrolling.rootPlaneRasterCount);
}

TEST_P(FindOverlayWithSiteIsolation, ChatLogAppendRasterizesOnePlaneTile)
{
    // Each line starts with a match whose ring meets only one plane tile.
    static constexpr CGFloat deviceScale { 2 };
    static constexpr auto countFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay) };
    StringBuilder childBody;
    childBody.append("<style>body { margin: 0; background: white; font: 11px/32px Menlo } div { height: 32px; padding-left: 20px }</style>"_s);
    for (unsigned i = 0; i < 20; ++i)
        childBody.append("<div>qx line "_s, i, "</div>"_s);
    childBody.append("<script>"
        "let isKeepingToEnd = false;"
        "let offset = 0;"
        "function keepToEnd() {"
        "    if (!isKeepingToEnd)"
        "        return;"
        "    offset = 1 - offset;"
        "    document.scrollingElement.scrollTop = document.scrollingElement.scrollHeight - innerHeight - offset;"
        "    requestAnimationFrame(keepToEnd);"
        "}"
        "function appendLine() {"
        "    const line = document.createElement('div');"
        "    line.textContent = 'q' + 'x line ' + document.querySelectorAll('div').length;"
        "    document.body.appendChild(line);"
        "}"
        "</script>"_s);
    FrameSpec root {
        .body = makeString(matchStyle, "<p style='left: 600px; top: 40px'>qx</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = childBody.toString(),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
    loadPage(root, findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView waitForNextPresentationUpdate];
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    uint64_t childFrameID { frameIdentifier(webView, { 0 }) };

    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], 21u);
    settledFindOverlayStatistics(webView);
    [webView objectByEvaluatingJavaScript:@"isKeepingToEnd = true; requestAnimationFrame(keepToEnd); true" inFrame:childFrame.get()];

    // On a busy machine, the planes can change during a measurement, and a change of planes paints main plane tiles.
    bool didMeasure { false };
    unsigned lineCount { 20 };
    NSUInteger countCallbackCount { 0 };
    for (unsigned attempt = 0; attempt < 5 && !didMeasure; ++attempt) {
        auto promoted { waitForFindOverlayStatistics(webView, [](auto& statistics) {
            return statistics.rootPlanes == 1;
        }) };
        if (promoted.rootPlanes != 1)
            break;

        auto start { findOverlayStatistics(webView, childFrameID) };
        [webView objectByEvaluatingJavaScript:@"appendLine(); true" inFrame:childFrame.get()];
        ++lineCount;
        [webView _countStringMatches:@"qx" options:countFindOptions maxCount:everyMatch];
        EXPECT_TRUE(Util::waitFor([&] {
            return [findDelegate countCallbackCount] > countCallbackCount;
        }));
        countCallbackCount = [findDelegate countCallbackCount];
        EXPECT_EQ([findDelegate countedMatchCount], lineCount + 1);
        EXPECT_TRUE(Util::waitFor([&] {
            return receivedFindOverlayDataCount(webView, childFrameID) > start.receivedFindOverlayDataCount;
        }));
        EXPECT_TRUE(Util::waitFor([&] {
            return WindowCapture { webView }.showsHole(textRectInView(webView, { 0 }, @"qx", lineCount - 1));
        }));
        auto end { findOverlayStatistics(webView, childFrameID) };
        if (start.rootPlanes != 1 || end.rootPlanes != 1 || end.planePromotions != start.planePromotions || end.planeDemotions != start.planeDemotions || end.incomingMainPlanes != start.incomingMainPlanes)
            continue;

        didMeasure = true;
        EXPECT_EQ(end.mainPlaneRasterCount(), start.mainPlaneRasterCount());
        EXPECT_GE(end.rootPlaneRasterCount - start.rootPlaneRasterCount, 1u);
        EXPECT_LE(end.rootPlaneRasterCount - start.rootPlaneRasterCount, 2u);
    }
    [webView objectByEvaluatingJavaScript:@"isKeepingToEnd = false; true" inFrame:childFrame.get()];
    EXPECT_TRUE(didMeasure);
}

TEST_P(FindOverlayWithSiteIsolation, MainFrameScrollKeepsPlaneOverItsFrame)
{
    // The main plane's coverage clips the tall child frame's plane, so a main frame scroll gives the plane another clip rect.
    static constexpr CGRect childFrameRect { { 100, 100 }, { 600, 1500 } };
    MatchGrid childGrid { .origin = { 50, 20 }, .columns = 4, .rows = 150, .cellSize = { 100, 60 }, .font = "16px Menlo"_s, .token = "qx"_s };
    FrameSpec root {
        .body = makeString(matchStyle, "<p style='left: 760px; top: 40px'>qx</p><div style='position: absolute; top: 0; width: 1px; height: 4000px'></div>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = gridPageMarkup({ childGrid }, selfScrollingScript),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 100px; width: 600px; height: 1500px; border: none'"_s,
        } },
    };
    loadPage(root, findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    RetainPtr childFrame { frameInfo(webView, { 0 }) };

    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], 601u);
    settledFindOverlayStatistics(webView);

    Vector<CGFloat> columnPositions;
    for (NSValue *value in [webView _findOverlayHoleRectsForTesting]) {
        CGRect rect { [value rectValue] };
        if (CGRectContainsRect(childFrameRect, rect) && !columnPositions.contains(CGRectGetMinX(rect)))
            columnPositions.append(CGRectGetMinX(rect));
    }
    EXPECT_EQ(columnPositions.size(), 4u);

    startSelfScrolling(webView, childFrame.get());
    auto promoted { waitForFindOverlayStatistics(webView, [](auto& statistics) {
        return statistics.rootPlanes == 1;
    }) };
    ASSERT_EQ(promoted.rootPlanes, 1u);

    [webView objectByEvaluatingJavaScript:@"scrollTo(0, 256); true"];
    size_t sampleCount { 0 };
    size_t misplacedSampleCount { 0 };
    CGFloat misplacedHolePosition { 0 };
    for (unsigned i = 0; i < 100; ++i) {
        [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.002]];
        bool isMisplaced { false };
        for (NSArray<NSValue *> *planeHoleRects in [webView _findOverlayRootPlaneHoleRectsForTesting]) {
            for (NSValue *value in planeHoleRects) {
                if (!columnPositions.contains(CGRectGetMinX([value rectValue]))) {
                    isMisplaced = true;
                    misplacedHolePosition = CGRectGetMinX([value rectValue]);
                }
            }
        }
        ++sampleCount;
        if (isMisplaced)
            ++misplacedSampleCount;
    }
    auto afterScroll { findOverlayStatistics(webView) };
    stopSelfScrolling(webView, childFrame.get());

    EXPECT_GT(afterScroll.planePromotions, promoted.planePromotions);
    EXPECT_EQ(misplacedSampleCount, 0u) << "of " << sampleCount << " samples; a hole of the plane was at x = " << misplacedHolePosition;
}

TEST_P(FindOverlayWithSiteIsolation, PlaneBeingReplacedFollowsItsFrame)
{
    // With raster results held, a main frame scroll that gives the frame's plane another clip rect leaves the old plane on screen.
    static constexpr CGRect childFrameRect { { 100, 100 }, { 600, 1500 } };
    static constexpr CGFloat rowHeight { 60 };
    MatchGrid childGrid { .origin = { 50, 20 }, .columns = 4, .rows = 150, .cellSize = { 100, rowHeight }, .font = "16px Menlo"_s, .token = "qx"_s };
    FrameSpec root {
        .body = makeString(matchStyle, "<p style='left: 760px; top: 40px'>qx</p><div style='position: absolute; top: 0; width: 1px; height: 4000px'></div>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = gridPageMarkup({ childGrid }, selfScrollingScript),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 100px; width: 600px; height: 1500px; border: none'"_s,
        } },
    };
    loadPage(root, findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    RetainPtr childFrame { frameInfo(webView, { 0 }) };

    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    settledFindOverlayStatistics(webView);

    auto offsetInRow { [](CGRect holeRect, double scrollPosition) {
        double offset { std::fmod(CGRectGetMinY(holeRect) + scrollPosition, rowHeight) };
        return offset < 0 ? offset + rowHeight : offset;
    } };
    double scrollPositionAtRest { scrollY(webView, { 0 }) };
    Vector<double> offsetsAtRest;
    for (NSValue *value in [webView _findOverlayHoleRectsForTesting]) {
        CGRect rect { [value rectValue] };
        if (CGRectContainsRect(CGRectInset(childFrameRect, 1, 1), rect))
            offsetsAtRest.appendIfNotContains(offsetInRow(rect, scrollPositionAtRest));
    }
    ASSERT_EQ(offsetsAtRest.size(), 1u);

    startSelfScrolling(webView, childFrame.get());
    auto promoted { waitForFindOverlayStatistics(webView, [](auto& statistics) {
        return statistics.rootPlanes == 1;
    }) };
    ASSERT_EQ(promoted.rootPlanes, 1u);
    [webView _setFindOverlayHoldsRasterResultsForTesting:YES];
    [webView objectByEvaluatingJavaScript:@"scrollTo(0, 256); true"];
    auto replacing { waitForFindOverlayStatistics(webView, [&](auto& statistics) {
        return statistics.incomingMainPlanes > promoted.incomingMainPlanes;
    }) };
    stopSelfScrolling(webView, childFrame.get());

    // The scroll steps were 2 points, so 7 more points leave a plane that stopped following the frame off by an odd distance.
    double scrollPosition { [[webView objectByEvaluatingJavaScript:@"document.scrollingElement.scrollTop += 7; scrollY" inFrame:childFrame.get()] doubleValue] };
    bool followsFrame { Util::waitFor([&] {
        NSArray<NSArray<NSValue *> *> *planeHoleRects { [webView _findOverlayRootPlaneHoleRectsForTesting] };
        if (planeHoleRects.count != 1 || !planeHoleRects[0].count)
            return false;
        for (NSValue *value in planeHoleRects[0]) {
            if (offsetInRow([value rectValue], scrollPosition) != offsetsAtRest[0])
                return false;
        }
        return true;
    }) };
    auto afterScroll { findOverlayStatistics(webView) };
    [webView _setFindOverlayHoldsRasterResultsForTesting:NO];

    EXPECT_EQ(replacing.rootPlanes, 1u);
    EXPECT_EQ(afterScroll.planePromotions, promoted.planePromotions);
    EXPECT_TRUE(followsFrame);
}

TEST_P(FindOverlayWithSiteIsolation, PlanePromotionAndDemotionKeepSingleDim)
{
    MatchGrid childGrid { .origin = { 20, 20 }, .columns = 1, .rows = 60, .cellSize = { 40, 48 }, .font = "8px Menlo"_s, .token = "qx"_s };
    FrameSpec root {
        .body = makeString(matchStyle, "<p style='left: 600px; top: 40px'>qx</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = gridPageMarkup({ childGrid }, selfScrollingScript),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
    Vector<CGPoint> dimPoints {
        { 102, 300 }, { 483, 300 }, { 300, 152 }, { 300, 448 },
        { 97, 300 }, { 503, 300 }, { 300, 147 }, { 300, 453 },
        { 250, 200 }, { 380, 300 }, { 480, 440 }, mainDimPoint, { 650, 550 },
    };
    loadPage(root, findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    RetainPtr childFrame { frameInfo(webView, { 0 }) };

    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    auto beforeScrolling { settledFindOverlayStatistics(webView) };

    size_t sampleCount { 0 };
    size_t differentDimSampleCount { 0 };
    size_t dimmedTwiceSampleCount { 0 };
    int largestDifference { 0 };
    CGPoint largestDifferencePoint { CGPointZero };
    auto sampleUntilPlaneCount { [webView = webView, &dimPoints, &dimmedTwiceSampleCount, &sampleCount, &differentDimSampleCount, &largestDifference, &largestDifferencePoint](NSUInteger planeCount) {
        size_t consecutiveSampleCount { 0 };
        auto deadline { MonotonicTime::now() + 10_s };
        while (consecutiveSampleCount < 20 && MonotonicTime::now() < deadline) {
            [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.002]];
            consecutiveSampleCount = findOverlayPlaneLayerCount(webView) == planeCount ? consecutiveSampleCount + 1 : 0;
            auto layers { findOverlayLayerStates(webView) };
            if (!layers.isEmpty() && layers[0].dimsPlaneTwice)
                ++dimmedTwiceSampleCount;
            auto values { windowRedValues(webView, dimPoints, WaitsForWindowRendering::No) };
            if (values.size() != dimPoints.size())
                continue;
            ++sampleCount;
            bool hasDifferentDim { false };
            for (size_t i = 0; i < dimPoints.size(); ++i) {
                int difference { std::abs(values[i] - dimOverWhite) };
                hasDifferentDim |= difference > 4;
                if (difference > largestDifference) {
                    largestDifference = difference;
                    largestDifferencePoint = dimPoints[i];
                }
            }
            if (hasDifferentDim)
                ++differentDimSampleCount;
        }
        return consecutiveSampleCount >= 20;
    } };

    startSelfScrolling(webView, childFrame.get());
    EXPECT_TRUE(sampleUntilPlaneCount(1));
    stopSelfScrolling(webView, childFrame.get());
    EXPECT_TRUE(sampleUntilPlaneCount(0));

    auto afterScrolling { findOverlayStatistics(webView) };
    EXPECT_GT(afterScrolling.planePromotions, beforeScrolling.planePromotions);
    EXPECT_GT(afterScrolling.planeDemotions, beforeScrolling.planeDemotions);
    EXPECT_EQ(dimmedTwiceSampleCount, 0u);
    EXPECT_EQ(differentDimSampleCount, 0u) << "of " << sampleCount << " samples; the largest difference from " << dimOverWhite << " is " << largestDifference
        << " at (" << largestDifferencePoint.x << ", " << largestDifferencePoint.y << ")";
}

TEST_P(FindOverlayWithSiteIsolation, OverlappingSelfScrollingFramesDimOnce)
{
    // dimPoints are in the overlap of the two frames, in each frame alone and in the main frame.
    MatchGrid childGrid { .origin = { 20, 20 }, .columns = 1, .rows = 60, .cellSize = { 40, 48 }, .font = "8px Menlo"_s, .token = "qx"_s };
    FrameSpec root {
        .body = makeString(matchStyle, "<p style='left: 700px; top: 40px'>qx</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = gridPageMarkup({ childGrid }, selfScrollingScript),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
        }, {
            .host = "c.com"_s,
            .body = gridPageMarkup({ childGrid }, selfScrollingScript),
            .iframeAttributes = "style='position: absolute; left: 250px; top: 250px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
    Vector<CGPoint> dimPoints { { 400, 350 }, { 480, 430 }, { 350, 300 }, { 200, 200 }, { 600, 500 }, mainDimPoint };
    loadPage(root, findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    ASSERT_TRUE(hasOwnProcess(webView, { 1 }));
    RetainPtr firstFrame { frameInfo(webView, { 0 }) };
    RetainPtr secondFrame { frameInfo(webView, { 1 }) };

    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    auto beforeScrolling { settledFindOverlayStatistics(webView) };

    startSelfScrolling(webView, firstFrame.get());
    startSelfScrolling(webView, secondFrame.get());
    EXPECT_TRUE(Util::waitFor([&] {
        return selfScrollStepCount(webView, firstFrame.get()) >= 10 && selfScrollStepCount(webView, secondFrame.get()) >= 10;
    }));
    size_t sampleCount { 0 };
    int largestDifference { 0 };
    CGPoint largestDifferencePoint { CGPointZero };
    for (unsigned i = 0; i < 20; ++i) {
        auto values { windowRedValues(webView, dimPoints) };
        if (values.size() != dimPoints.size())
            continue;
        ++sampleCount;
        for (size_t j = 0; j < dimPoints.size(); ++j) {
            int difference { std::abs(values[j] - dimOverWhite) };
            if (difference > largestDifference) {
                largestDifference = difference;
                largestDifferencePoint = dimPoints[j];
            }
        }
    }
    stopSelfScrolling(webView, firstFrame.get());
    stopSelfScrolling(webView, secondFrame.get());
    auto afterScrolling { findOverlayStatistics(webView) };

    EXPECT_EQ(afterScrolling.planePromotions, beforeScrolling.planePromotions);
    EXPECT_GT(sampleCount, 0u);
    EXPECT_LE(largestDifference, 4) << "over " << sampleCount << " samples, at (" << largestDifferencePoint.x << ", " << largestDifferencePoint.y << ")";
}

TEST_P(FindOverlayWithSiteIsolation, FarScrolledSelfScrollingFrameStaysDimmed)
{
    // farScrollPosition is past the end of a root plane's tiles, so the frame gets no root plane.
    static constexpr unsigned farScrollPosition { 1100000 };
    FrameSpec root {
        .body = makeString(matchStyle, "<p style='left: 700px; top: 40px'>qx</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = makeString(matchStyle, "<div style='position: absolute; top: 0; width: 1px; height: 2000000px'></div><p style='left: 20px; top: 20px'>qx</p><p style='left: 20px; top: 1100100px'>qx</p>"_s, selfScrollingScript),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
    Vector<CGPoint> dimPoints { { 300, 300 }, { 450, 400 }, { 250, 180 } };
    loadPage(root, findOverlayConfiguration());
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"document.scrollingElement.scrollTop = %u; true", farScrollPosition] inFrame:childFrame.get()];
    EXPECT_EQ(scrollY(webView, { 0 }), static_cast<double>(farScrollPosition));

    [webView _findString:@"qx" options:overlayFindOptions maxCount:everyMatch];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], 3u);
    auto atRest { settledFindOverlayStatistics(webView) };
    auto valuesAtRest { windowRedValues(webView, dimPoints) };
    ASSERT_EQ(valuesAtRest.size(), dimPoints.size());
    for (size_t i = 0; i < dimPoints.size(); ++i)
        EXPECT_NEAR(valuesAtRest[i], dimOverWhite, 4) << "at rest, at (" << dimPoints[i].x << ", " << dimPoints[i].y << ")";

    startSelfScrolling(webView, childFrame.get());
    unsigned startScrollStepCount { selfScrollStepCount(webView, childFrame.get()) };
    unsigned scrollStepCount { 0 };
    int largestDifference { 0 };
    unsigned sampleCount { 0 };
    unsigned planeLayerSampleCount { 0 };
    auto start { MonotonicTime::now() };
    while ((MonotonicTime::now() - start < 1_s || scrollStepCount < 20) && MonotonicTime::now() - start < 10_s) {
        // Without spinning the run loop between captures, the frame does not scroll.
        Util::runFor(10_ms);
        scrollStepCount = selfScrollStepCount(webView, childFrame.get()) - startScrollStepCount;
        if (findOverlayPlaneLayerCount(webView))
            ++planeLayerSampleCount;
        auto values { windowRedValues(webView, dimPoints, WaitsForWindowRendering::No) };
        if (values.size() != dimPoints.size())
            continue;
        ++sampleCount;
        for (int value : values)
            largestDifference = std::max(largestDifference, std::abs(value - dimOverWhite));
    }
    auto moving { findOverlayStatistics(webView) };
    stopSelfScrolling(webView, childFrame.get());

    EXPECT_GE(scrollStepCount, 20u);
    EXPECT_GT(moving.mappingPasses, atRest.mappingPasses);
    EXPECT_EQ(moving.planePromotions, atRest.planePromotions);
    EXPECT_EQ(planeLayerSampleCount, 0u);
    EXPECT_GT(sampleCount, 0u);
    EXPECT_LE(largestDifference, 4) << "over " << sampleCount << " samples";
}

void FindOverlay::checkDocumentOverlayIsNotDimmed(DocumentOverlayInstallOrder installOrder)
{
    RetainPtr configuration { [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES] };
    setFeatureEnabled(configuration.get(), @"FindOverlayInUIProcessEnabled", true);
    loadPage(mainAndChildFrame("hello"_s, "hello"_s), configuration);

    auto installDocumentOverlay { [this] {
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"!!window.internals.installMockPageOverlay('document')"] boolValue]);
        [webView waitForNextPresentationUpdate];
    } };
    if (installOrder == DocumentOverlayInstallOrder::BeforeFind)
        installDocumentOverlay();

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    // A document overlay container installed before the find stays above the find overlay's container.
    bool isLastSublayer { installOrder == DocumentOverlayInstallOrder::AfterFind };
    ASSERT_TRUE(waitForFindOverlayLayer(webView, [isLastSublayer](auto& layer) {
        return layer.isLastSublayerOfMainFrameContentRoot == isLastSublayer && layer.opacity == 1 && layer.presentationOpacity >= 0.999 && !layer.opacityAnimation;
    }));

    if (installOrder == DocumentOverlayInstallOrder::AfterFind)
        installDocumentOverlay();
    static constexpr CGPoint strokePoint { 50, 400 };
    auto colorsWithFindOverlay { stableColors(webView, { strokePoint, mainDimPoint }) };

    [webView _hideFindUI];
    EXPECT_TRUE(Util::waitFor([&] {
        return findOverlayLayerStates(webView).isEmpty();
    }));
    auto colorsWithoutFindOverlay { stableColors(webView, { strokePoint, mainDimPoint }) };
    ASSERT_EQ(colorsWithFindOverlay.size(), 2u);
    ASSERT_EQ(colorsWithoutFindOverlay.size(), 2u);
    EXPECT_LT(colorsWithoutFindOverlay[0][0], 60);
    EXPECT_GT(colorsWithoutFindOverlay[0][1], 220);
    for (size_t channel = 0; channel < 3; ++channel)
        EXPECT_NEAR(colorsWithFindOverlay[0][channel], colorsWithoutFindOverlay[0][channel], 3) << "channel " << channel;
    EXPECT_NEAR(colorsWithFindOverlay[1][0], dimOverWhite, 2);
    EXPECT_EQ(colorsWithoutFindOverlay[1][0], 255);
}

TEST_P(FindOverlay, DocumentOverlayInstalledAfterFindIsNotDimmed)
{
    checkDocumentOverlayIsNotDimmed(DocumentOverlayInstallOrder::AfterFind);
}

TEST_P(FindOverlay, DocumentOverlayInstalledBeforeFindIsNotDimmed)
{
    checkDocumentOverlayIsNotDimmed(DocumentOverlayInstallOrder::BeforeFind);
}

TEST_P(FindOverlay, OverlayFollowsLiveResize)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s));

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));

    [[webView window] setContentSize:NSMakeSize(1000, 700)];
    [webView setFrame:NSMakeRect(0, 0, 1000, 700)];
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(waitForFindOverlayLayer(webView, [](auto& layer) {
        return CGRectEqualToRect(layer.frameInSuperlayer, layer.superlayerBounds) && CGRectGetWidth(layer.superlayerBounds) >= 1000 && CGRectGetHeight(layer.superlayerBounds) >= 700;
    }));

    auto values { stableRedValues(webView, { { 950, 650 }, { 900, 100 }, { 100, 650 } }) };
    ASSERT_EQ(values.size(), 3u);
    for (auto value : values)
        EXPECT_NEAR(value, dimOverWhite, 2);
}

#if ENABLE(UNIFIED_PDF)

TEST_P(FindOverlay, MainFramePDFUsesWebProcessOverlay)
{
    RetainPtr configuration { configurationForWebViewTestingUnifiedPDF() };
    setFeatureEnabled(configuration.get(), @"FindOverlayInUIProcessEnabled", true);
    FindTestPage page { "/test.pdf"_s, GetParam(), configuration, FindTestFixtures::pdfResources() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    Vector<CGPoint> points { { 400, 450 }, { 650, 550 }, { 150, 550 } };
    auto before { stableColors(webView, points) };
    ASSERT_EQ(before.size(), points.size());

    [webView _findString:@"555" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_GT([findDelegate matchCount], 0u);

    Vector<RGB> after;
    EXPECT_TRUE(Util::waitFor([&] {
        after = stableColors(webView, points);
        return after.size() == points.size() && after[0][0] <= dimmed(before[0][0]) + 3;
    }));
    ASSERT_EQ(after.size(), points.size());
    for (size_t i = 0; i < points.size(); ++i) {
        for (size_t channel = 0; channel < 3; ++channel)
            EXPECT_NEAR(after[i][channel], dimmed(before[i][channel]), 3) << "at (" << points[i].x << ", " << points[i].y << ") channel " << channel;
    }
    EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
}

#endif // ENABLE(UNIFIED_PDF)

TEST_P(FindOverlay, FirstFindFadesInTogether)
{
    enum class Variant : uint8_t { Plain, StoppedChild, AfterChildNavigation };
    for (auto variant : { Variant::Plain, Variant::StoppedChild, Variant::AfterChildNavigation }) {
        SCOPED_TRACE(static_cast<int>(variant));
        auto nextChild { makeString(matchStyle, "<p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 60px'>hello</p>"_s) };
        FindTestPage page { mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configurationWithFindOverlayInUIProcess(true), htmlResources({ { "/next"_s, nextChild } }) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];

        if (variant == Variant::AfterChildNavigation) {
            RetainPtr navigationDelegate { adoptNS([TestNavigationDelegate new]) };
            [navigationDelegate allowAnyTLSCertificate];
            [webView setNavigationDelegate:navigationDelegate.get()];
            [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').src = 'https://c.com/next'"];
            [navigationDelegate waitForDidFinishLoadInSubframe];
            [webView waitForNextPresentationUpdate];
        }

        std::optional<StoppedProcess> stoppedChild;
        if (variant == Variant::StoppedChild && hasOwnProcess(webView, { 0 }))
            stoppedChild.emplace(processIdentifier(webView, { 0 }));

        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];

        Vector<OpacitySample> opacitySamples;
        ASSERT_TRUE(sampleFindOverlayOpacityUntil(webView, opacitySamples, [](auto& sample) {
            return !!sample.opacityAnimation;
        }));
        auto fade { *opacitySamples.last().opacityAnimation };
        EXPECT_EQ(fade.duration, WebCore::PageOverlay::fadeAnimationDuration().seconds());
        EXPECT_EQ(fade.timingFunctionControlPoints, timingFunctionControlPoints([CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut]));

        Vector<std::pair<int, int>> samples;
        size_t maximumOverlayCount { 0 };
        EXPECT_TRUE(Util::waitFor([&] {
            auto values { windowRedValues(webView, { mainDimPoint, childDimPoint }) };
            if (values.size() == 2)
                samples.append({ values[0], values[1] });
            auto layers { findOverlayLayerStates(webView) };
            maximumOverlayCount = std::max(maximumOverlayCount, layers.size());
            return layers.size() == 1 && isShownAfterFadingIn(layers[0]);
        }));
        EXPECT_EQ(maximumOverlayCount, 1u);
        for (auto [mainValue, childValue] : samples)
            EXPECT_NEAR(mainValue, childValue, 4);

        expectPageDimmed(webView);
        if (stoppedChild)
            EXPECT_EQ([findDelegate callbackCount], 0u);
        stoppedChild.reset();
        EXPECT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_EQ([findDelegate matchCount], 4u);
    }
}

TEST_P(FindOverlay, FirstFindAfterMainFrameNavigationShowsOverlay)
{
    enum class Variant : uint8_t { Reload, CrossSite, BackFromCrossSite, BackFromCrossSiteWithOnlyChildMatches };
    for (auto variant : { Variant::Reload, Variant::CrossSite, Variant::BackFromCrossSite, Variant::BackFromCrossSiteWithOnlyChildMatches }) {
#if !defined(NDEBUG)
        // FIXME: With site isolation this variant can hit LayerRepresentation's ASSERT(std::holds_alternative<PlatformLayerContainer>(m_data)) (rdar://178173007).
        if (GetParam() == SiteIsolation::On && variant == Variant::BackFromCrossSiteWithOnlyChildMatches)
            continue;
#endif
        SCOPED_TRACE(static_cast<int>(variant));
        auto nextPage { makeString(matchStyle, "<p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 60px'>hello</p>"_s) };
        FindTestPage page { mainAndChildFrame("hello"_s, "hello goodbye"_s), GetParam(), configurationWithFindOverlayInUIProcess(true), htmlResources({ { "/next"_s, nextPage } }) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        RetainPtr navigationDelegate { adoptNS([TestNavigationDelegate new]) };
        [navigationDelegate allowAnyTLSCertificate];
        [webView setNavigationDelegate:navigationDelegate.get()];

        if (variant == Variant::Reload)
            [webView reload];
        else
            [webView evaluateJavaScript:@"location.href = 'https://c.com/next'" completionHandler:nil];
        [navigationDelegate waitForDidFinishNavigation];
        if (variant == Variant::BackFromCrossSite || variant == Variant::BackFromCrossSiteWithOnlyChildMatches) {
            [webView goBack];
            [navigationDelegate waitForDidFinishNavigation];
        }

        // Do not wait for a presentation update so that the find reply can come before the first layer tree commit.
        NSString *query { variant == Variant::BackFromCrossSiteWithOnlyChildMatches ? @"goodbye" : @"hello" };
        [webView _findString:query options:overlayFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));

        Vector<CGRect> matchRects;
        if (variant != Variant::BackFromCrossSiteWithOnlyChildMatches)
            matchRects.append(textRectInView(webView, { }, @"hello", 1));
        if (variant != Variant::CrossSite)
            matchRects.append(textRectInView(webView, { 0 }, query, 1));
        EXPECT_TRUE(Util::waitFor([&] {
            return showsHoles(webView, matchRects);
        }));
    }
}

TEST_P(FindOverlay, HideFindUIBeforeMainFrameCommitAfterGoingBackShowsNoOverlay)
{
    FindTestPage page { mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configurationWithFindOverlayInUIProcess(true), htmlResources({ { "/next"_s, makeString(matchStyle, "<p>next</p>"_s) } }) };
    TestWKWebView *webView { page.webView() };
    RetainPtr navigationDelegate { adoptNS([TestNavigationDelegate new]) };
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView evaluateJavaScript:@"location.href = 'https://c.com/next'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
    // Call _hideFindUI from the find callback so that _hideFindUI follows the find reply and can precede the first layer tree commit.
    [findDelegate setDidFindMatchesHandler:^{
        [webView _hideFindUI];
    }];
    [webView _setFindDelegate:findDelegate.get()];
    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    [webView waitForNextPresentationUpdate];

    EXPECT_TRUE(Util::waitFor([&] {
        return findOverlayLayerStates(webView).isEmpty();
    }));
    expectPageUndimmed(webView);
}

TEST_P(FindOverlay, ScrollingChildFrameWhileOverlayUpdates)
{
    StringBuilder childMarkup;
    childMarkup.append(matchStyle, "<style>body { height: 3000px }</style>"_s);
    for (unsigned top = 20; top < 3000; top += 200)
        childMarkup.append("<p style='left: 20px; top: "_s, top, "px'>hello</p>"_s);
    FrameSpec root {
        .body = makeString(matchStyle, "<p style='left: 20px; top: 20px'>world</p><p style='left: 20px; top: 60px'>hello</p>"
            "<div id='box' style='position: absolute; left: 600px; top: 300px; width: 50px; height: 50px; background: #ccc'></div>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = childMarkup.toString(),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
    loadPage(root);

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));

    // The loop's finds match only in the main frame, so no find scrolls the child frame.
    CGPoint pointOverChildFrame { [webView convertPoint:CGPointMake(300, 300) toView:nil] };
    constexpr unsigned iterationCount { 40 };
    for (unsigned i = 0; i < iterationCount; ++i) {
        [webView wheelEventAtPoint:pointOverChildFrame wheelDelta:CGSizeMake(0, -10)];
        [webView _findString:(i % 2 ? @"world" : @"wor") options:overlayFindOptions maxCount:1000];
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"document.getElementById('box').style.left = '%upx'; true", 600 + i]];
    }
    EXPECT_TRUE(waitForFindCallbacks(findDelegate.get(), 1 + iterationCount));

    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    int childScrollY { 0 };
    int previousChildScrollY { -1 };
    EXPECT_TRUE(Util::waitFor([&] {
        previousChildScrollY = std::exchange(childScrollY, [[webView objectByEvaluatingJavaScript:@"scrollY" inFrame:childFrame.get()] intValue]);
        return childScrollY >= 200 && childScrollY == previousChildScrollY;
    }));

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2 + iterationCount));
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollY" inFrame:childFrame.get()] intValue], childScrollY);

    std::optional<CGRect> visibleChildMatchRect;
    for (unsigned occurrence = 0; occurrence < 15 && !visibleChildMatchRect; ++occurrence) {
        CGRect rect { textRectInView(webView, { 0 }, @"hello", occurrence) };
        if (CGRectContainsRect(CGRectMake(110, 160, 380, 280), rect))
            visibleChildMatchRect = rect;
    }
    ASSERT_TRUE(visibleChildMatchRect);
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(*visibleChildMatchRect);
    }));
    auto values { stableRedValues(webView, { mainDimPoint, childDimPoint }) };
    ASSERT_EQ(values.size(), 2u);
    EXPECT_NEAR(values[0], dimOverWhite, 2);
}

TEST_P(FindOverlay, IndicateFindMatchKeepsIndicatorWhileOverlayShows)
{
    auto body { makeString(matchStyle, "<p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 60px'>hello</p>"_s) };
    auto hasInstalledIndicator { [](TestWKWebView *webView) {
        return !CGRectIsNull(FindStateSnapshot::capture(webView).textIndicatorRect);
    } };

    for (bool findOverlayInUIProcess : findOverlayInUIProcessValues()) {
        SCOPED_TRACE(findOverlayInUIProcess ? "find overlay in the UI process" : "find overlay in the web process");
        FindTestPage page { FindTestFixtures::singleFrame(body), GetParam(), configurationWithFindOverlayInUIProcess(findOverlayInUIProcess) };
        TestWKWebView *webView { page.webView() };
        FindCAPITester find { webView };

        find.findStringMatches(@"hello", kWKFindOptionsCaseInsensitive | kWKFindOptionsShowOverlay, 100);
        if (!findOverlayInUIProcess) {
            EXPECT_TRUE(Util::waitFor([&] {
                auto values { windowRedValues(webView, { mainDimPoint }) };
                return values.size() == 1 && values[0] <= dimOverWhite + 2;
            }));
        }
        find.indicateFindMatch(1);
        EXPECT_TRUE(Util::waitFor([&] {
            return hasInstalledIndicator(webView);
        }));

        FindTestPage pageWithoutOverlay { FindTestFixtures::singleFrame(body), GetParam(), configurationWithFindOverlayInUIProcess(findOverlayInUIProcess) };
        TestWKWebView *webViewWithoutOverlay { pageWithoutOverlay.webView() };
        FindCAPITester findWithoutOverlay { webViewWithoutOverlay };
        findWithoutOverlay.findStringMatches(@"hello", kWKFindOptionsCaseInsensitive, 100);
        findWithoutOverlay.indicateFindMatch(1);
        EXPECT_TRUE(Util::waitFor([&] {
            return hasInstalledIndicator(webViewWithoutOverlay);
        }));
        EXPECT_TRUE(Util::waitFor([&] {
            return !hasInstalledIndicator(webViewWithoutOverlay);
        }));

        EXPECT_TRUE(hasInstalledIndicator(webView));
    }
}

TEST_P(FindOverlay, PreferencesTurnedOffUseWebProcessOverlay)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s));

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

    setFeatureEnabled([webView configuration], @"FindOverlayInUIProcessEnabled", false);
    setFeatureEnabled([webView configuration], @"FindOverlayInUIProcessWithSiteIsolationEnabled", false);
    EXPECT_TRUE(Util::waitFor([&] {
        waitForRenderingUpdateInMainFrame(webView);
        return findOverlayLayerStates(webView).isEmpty();
    }));

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    Vector<int> values;
    EXPECT_TRUE(Util::waitFor([&] {
        values = stableRedValues(webView, { mainDimPoint, childDimPoint });
        return values.size() == 2 && values[0] <= dimOverWhite + 2;
    }));
    ASSERT_EQ(values.size(), 2u);
    EXPECT_NEAR(values[0], dimOverWhite, 2);
    EXPECT_NEAR(values[1], dimOverWhite, 4);
    EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
}

TEST_P(FindOverlay, DefaultConfigurationUsesUIProcessOverlayOnlyWithSiteIsolation)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s), nil);

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    if (GetParam() == SiteIsolation::On) {
        EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
        EXPECT_TRUE(Util::waitFor([&] {
            return [[webView _findMatchRectsByFrameForTesting] count] == 2;
        }));
    } else {
        EXPECT_TRUE(Util::waitFor([&] {
            auto values { windowRedValues(webView, { mainDimPoint }) };
            return values.size() == 1 && values[0] <= dimOverWhite + 2;
        }));
        EXPECT_EQ([[webView _findMatchRectsByFrameForTesting] count], 0u);
    }
    expectPageDimmed(webView);
    EXPECT_EQ(findOverlayLayerStates(webView).size(), GetParam() == SiteIsolation::On ? 1u : 0u);
}

TEST_P(FindOverlay, MatchesOnlyInCrossSiteFrameDimPageByDefault)
{
    loadPage(mainAndChildFrame("nothing"_s, "hello"_s), nil);

    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], 2u);
    auto childMatchRects { unselectedMatchRects(webView, @"hello", { { 0 } }) };
    EXPECT_EQ(childMatchRects.size(), 1u);
    EXPECT_TRUE(Util::waitFor([&] {
        auto values { windowRedValues(webView, { mainDimPoint, childDimPoint }) };
        return values.size() == 2 && values[0] <= dimOverWhite + 2 && values[1] <= dimOverWhite + 4 && showsHoles(webView, childMatchRects);
    }));
}

TEST_P(FindOverlay, SiteIsolationSwitchOffUsesWebProcessOverlay)
{
    RetainPtr configuration { adoptNS([WKWebViewConfiguration new]) };
    setFeatureEnabled(configuration.get(), @"FindOverlayInUIProcessWithSiteIsolationEnabled", false);
    loadPage(mainAndChildFrame("hello"_s, "hello"_s), configuration);

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_TRUE(Util::waitFor([&] {
        auto values { windowRedValues(webView, { mainDimPoint }) };
        return values.size() == 1 && values[0] <= dimOverWhite + 2;
    }));
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
    EXPECT_EQ([[webView _findMatchRectsByFrameForTesting] count], 0u);
}

TEST_P(FindOverlay, SubframeProvisionalLoadFadesWholeOverlay)
{
    auto body { makeString(matchStyle, "<p style='left: 20px; top: 20px'>hello</p>"_s) };
    FrameSpec root {
        .body = body,
        .children = {
            { .body = body, .iframeAttributes = "style='position: absolute; left: 100px; top: 100px; width: 400px; height: 180px; border: none'"_s },
            { .host = "b.com"_s, .body = body, .iframeAttributes = "style='position: absolute; left: 100px; top: 350px; width: 400px; height: 180px; border: none'"_s },
        },
    };
    auto nextPage { makeString(matchStyle, "<p style='left: 20px; top: 20px'>next</p>"_s) };
    loadPage(root, configurationWithFindOverlayInUIProcess(true), htmlResources({ { "/next"_s, nextPage } }));

    Vector<CGPoint> dimPoints { mainDimPoint, { 300, 200 }, { 300, 450 } };
    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], 3u);
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
    auto dimmedValues { stableRedValues(webView, dimPoints) };
    ASSERT_EQ(dimmedValues.size(), dimPoints.size());
    for (size_t i = 0; i < dimPoints.size(); ++i)
        EXPECT_NEAR(dimmedValues[i], dimOverWhite, 4) << "at (" << dimPoints[i].x << ", " << dimPoints[i].y << ")";

    RetainPtr navigationDelegate { navigationDelegateAllowingAnyCertificate(webView) };
    bool didFinishLoadInSubframe { false };
    [navigationDelegate setDidFinishLoadWithRequestInFrame:makeBlockPtr([&](WKWebView *, NSURLRequest *, WKFrameInfo *frame) {
        if (!frame.isMainFrame)
            didFinishLoadInSubframe = true;
    }).get()];
    [webView evaluateJavaScript:@"document.body.appendChild(Object.assign(document.createElement('iframe'), { src: 'https://c.com/next', style: 'position: absolute; left: 600px; top: 400px; width: 150px; height: 100px; border: none' }))" inFrame:nil completionHandler:nil];

    Vector<OpacitySample> samples;
    EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
    expectSingleFadeOut(samples);

    Util::run(&didFinishLoadInSubframe);
    auto values { stableRedValues(webView, dimPoints) };
    ASSERT_EQ(values.size(), dimPoints.size());
    for (size_t i = 0; i < dimPoints.size(); ++i)
        EXPECT_EQ(values[i], 255) << "at (" << dimPoints[i].x << ", " << dimPoints[i].y << ")";
}

TEST_P(FindOverlay, MainFrameProvisionalLoadKeepsOverlayUntilCommit)
{
    enum class Variant : bool { HeldResponse, PausedFadeOut };
    for (auto variant : { Variant::HeldResponse, Variant::PausedFadeOut }) {
        SCOPED_TRACE(static_cast<int>(variant));
        auto nextPage { makeString(matchStyle, "<p style='left: 20px; top: 20px'>next</p>"_s) };
        FindTestPage page { mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configurationWithFindOverlayInUIProcess(true), htmlResources({ { "/next"_s, nextPage } }) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];

        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

        RetainPtr navigationDelegate { navigationDelegateAllowingAnyCertificate(webView) };
        BlockPtr<void(WKNavigationResponsePolicy)> decideResponsePolicy;
        if (variant == Variant::HeldResponse) {
            [navigationDelegate setDecidePolicyForNavigationResponse:makeBlockPtr([&](WKNavigationResponse *, void (^decisionHandler)(WKNavigationResponsePolicy)) {
                decideResponsePolicy = makeBlockPtr(decisionHandler);
            }).get()];
        }
        bool didCommitNavigation { false };
        [navigationDelegate setDidCommitNavigation:makeBlockPtr([&](WKWebView *, WKNavigation *) {
            didCommitNavigation = true;
        }).get()];
        bool didFinishNavigation { false };
        [navigationDelegate setDidFinishNavigation:makeBlockPtr([&](WKWebView *, WKNavigation *) {
            didFinishNavigation = true;
        }).get()];
        // A paused fade out would dim the new page if the overlay moved to the new page's layers.
        RetainPtr containerLayer { findOverlayContainerLayer(webView) };
        ASSERT_TRUE(containerLayer);
        if (variant == Variant::PausedFadeOut)
            pauseFindOverlayFade(containerLayer.get());
        [webView evaluateJavaScript:@"location.href = '/next'" completionHandler:nil];

        Vector<OpacitySample> samples;
        if (variant == Variant::HeldResponse) {
            ASSERT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, [&](auto&) {
                return !!decideResponsePolicy;
            }));
            auto heldUntil { CACurrentMediaTime() + 2 * fadeDuration };
            EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, [&](auto& sample) {
                return sample.time > heldUntil;
            }));
            expectPageDimmed(webView);
            decideResponsePolicy(WKNavigationResponsePolicyAllow);
        }
        EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, [&](auto&) {
            return didCommitNavigation;
        }));
        auto firstChange { std::find_if_not(samples.begin(), samples.end() - 1, isShownWithoutFade) };
        EXPECT_EQ(firstChange, samples.end() - 1) << "sample " << (firstChange - samples.begin()) << " of " << samples.size();

        Vector<OpacitySample> samplesAfterCommit { samples.last() };
        EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samplesAfterCommit, hasFadedOut));
        expectSingleFadeOut(samplesAfterCommit);
        if (variant == Variant::PausedFadeOut)
            resumeFindOverlayFade(containerLayer.get());

        Util::run(&didFinishNavigation);
        [webView waitForNextPresentationUpdate];
        expectPageUndimmed(webView);
        EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
    }
}

TEST_P(FindOverlay, FailedFindFadesOutAndNextFindShowsHoles)
{
    static constexpr auto findOptionsWithoutWrapping { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay) };
    enum class Failure : uint8_t { NoMatch, StepPastLastMatch, TargetMatchRemoved };
    for (auto failure : { Failure::NoMatch, Failure::StepPastLastMatch, Failure::TargetMatchRemoved }) {
        SCOPED_TRACE(static_cast<int>(failure));
        loadPage(failure == Failure::TargetMatchRemoved ? mainAndChildFrameWithOneChildMatch() : mainAndChildFrame("hello"_s, "hello"_s));

        Vector<OpacitySample> samples;
        switch (failure) {
        case Failure::NoMatch:
            [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
            EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
            [webView _findString:@"hellozz" options:overlayFindOptions maxCount:1000];
            EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
            expectSingleFadeOut(samples);
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
            EXPECT_EQ([findDelegate matchCount], 0u);
            expectPageUndimmed(webView);
            [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
            break;
        case Failure::StepPastLastMatch:
            for (NSUInteger step = 1; step <= 4; ++step) {
                [webView _findString:@"hello" options:findOptionsWithoutWrapping maxCount:1000];
                ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), step));
                EXPECT_GT([findDelegate matchCount], 0u) << "step " << step;
            }
            EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
            [webView _findString:@"hello" options:findOptionsWithoutWrapping maxCount:1000];
            EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
            expectSingleFadeOut(samples);
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 5));
            EXPECT_EQ([findDelegate matchCount], 0u);
            [webView _findString:@"hello" options:static_cast<_WKFindOptions>(findOptionsWithoutWrapping | _WKFindOptionsBackwards) maxCount:1000];
            break;
        case Failure::TargetMatchRemoved:
            [webView _findString:@"hello" options:findOptionsWithoutWrapping maxCount:1000];
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
            ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
            {
                // With site isolation, the find fails although the child frame's process found a match.
                std::optional<StoppedProcess> stoppedChild;
                if (hasOwnProcess(webView, { 0 }))
                    stoppedChild.emplace(processIdentifier(webView, { 0 }));
                [webView _findString:@"hello" options:findOptionsWithoutWrapping maxCount:1000];
                [webView objectByEvaluatingJavaScript:@"document.querySelectorAll('p')[1].remove()"];
            }
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
            if (hasOwnProcess(webView, { 0 })) {
                EXPECT_EQ([findDelegate matchCount], 0u);
                EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
            }
            [webView _findString:@"hello" options:findOptionsWithoutWrapping maxCount:1000];
            break;
        }

        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), failure == Failure::StepPastLastMatch ? 6 : 3));
        EXPECT_GT([findDelegate matchCount], 0u);
        EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
        auto matchRects { unselectedMatchRects(webView, @"hello", { { }, { 0 } }) };
        EXPECT_EQ(matchRects.size(), failure == Failure::TargetMatchRemoved ? 1u : 3u);
        EXPECT_TRUE(Util::waitFor([&] {
            return showsHoles(webView, matchRects);
        }));
    }
}

TEST_P(FindOverlay, FindOrCountWithoutOverlayFadesOut)
{
    enum class Variant : uint8_t { Find, Count, FindWithStoppedChild };
    for (auto variant : { Variant::Find, Variant::Count, Variant::FindWithStoppedChild }) {
        SCOPED_TRACE(static_cast<int>(variant));
        FindTestPage page { mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configurationWithFindOverlayInUIProcess(true) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];

        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));

        {
            std::optional<StoppedProcess> stoppedChild;
            if (variant == Variant::FindWithStoppedChild && hasOwnProcess(webView, { 0 }))
                stoppedChild.emplace(processIdentifier(webView, { 0 }));

            if (variant == Variant::Count)
                [webView _countStringMatches:@"hello" options:findOptionsWithoutOverlay maxCount:1000];
            else
                [webView _findString:@"hello" options:findOptionsWithoutOverlay maxCount:1000];
            Vector<OpacitySample> samples;
            EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
            expectSingleFadeOut(samples);
        }

        if (variant == Variant::Count) {
            ASSERT_TRUE(Util::waitFor([&] {
                return [findDelegate countCallbackCount] >= 1;
            }));
            EXPECT_EQ([findDelegate countedMatchCount], 4u);
        } else {
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
            EXPECT_GT([findDelegate matchCount], 0u);
        }

        expectPageUndimmed(webView);
    }
}

void FindOverlay::checkReversalFadesFromCurrentOpacity(Reversal reversal)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s));
    bool reversesToFadeIn { reversal == Reversal::FindDuringFadeOut };

    // The first find creates the container layer that pauseFindOverlayFade() needs before the next fade.
    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    RetainPtr containerLayer { findOverlayContainerLayer(webView) };
    ASSERT_TRUE(containerLayer);
    Vector<OpacitySample> samples;
    if (!reversesToFadeIn) {
        [webView _hideFindUI];
        ASSERT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
    }

    auto find { [this] {
        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
        ASSERT_TRUE(waitForFindOverlayLayer(webView, [](auto& layer) {
            return layer.opacity == 1 && layer.opacityAnimation && layer.opacityAnimation->toValue == 1;
        }));
    } };
    pauseFindOverlayFade(containerLayer.get());
    if (reversesToFadeIn)
        [webView _hideFindUI];
    else
        find();
    advancePausedFindOverlayFade(containerLayer.get(), 0.3 * fadeDuration);
    auto sampleBeforeReversal { findOverlayOpacitySample(webView) };
    ASSERT_TRUE(sampleBeforeReversal.opacityAnimation);
    expectFindOverlayFade(*sampleBeforeReversal.opacityAnimation, reversesToFadeIn ? 0 : 1);
    EXPECT_NEAR(sampleBeforeReversal.opacityAnimation->timeSinceBegin, 0.3 * fadeDuration, 0.001);

    if (reversesToFadeIn)
        find();
    else
        [webView _hideFindUI];
    auto sampleAfterReversal { findOverlayOpacitySample(webView) };
    ASSERT_TRUE(sampleAfterReversal.opacityAnimation);
    expectFindOverlayFade(*sampleAfterReversal.opacityAnimation, reversesToFadeIn ? 1 : 0);
    EXPECT_NEAR(sampleAfterReversal.opacityAnimation->timeSinceBegin, 0.7 * fadeDuration, 0.001);
    EXPECT_NEAR(sampleAfterReversal.presentationOpacity, sampleBeforeReversal.presentationOpacity, 0.01);

    resumeFindOverlayFade(containerLayer.get());
    samples.clear();
    EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, reversesToFadeIn ? hasFadedIn : hasFadedOut));
    auto [leastOpaque, mostOpaque] { std::ranges::minmax_element(samples, { }, &OpacitySample::presentationOpacity) };
    ASSERT_NE(leastOpaque, samples.end());
    if (!reversesToFadeIn) {
        EXPECT_LE(mostOpaque->presentationOpacity, sampleBeforeReversal.presentationOpacity + 0.01) << "sample " << (mostOpaque - samples.begin()) << " of " << samples.size();
        expectPageUndimmed(webView);
        return;
    }
    EXPECT_GE(leastOpaque->presentationOpacity, sampleBeforeReversal.presentationOpacity - 0.01) << "sample " << (leastOpaque - samples.begin()) << " of " << samples.size();
    expectPageDimmed(webView);
    auto matchRects { unselectedMatchRects(webView, @"hello", { { }, { 0 } }) };
    EXPECT_EQ(matchRects.size(), 3u);
    EXPECT_TRUE(Util::waitFor([&] {
        return showsHoles(webView, matchRects);
    }));
}

TEST_P(FindOverlay, DismissDuringFadeInFadesFromCurrentOpacity)
{
    checkReversalFadesFromCurrentOpacity(Reversal::DismissDuringFadeIn);
}

TEST_P(FindOverlay, FindDuringFadeOutFadesFromCurrentOpacity)
{
    checkReversalFadesFromCurrentOpacity(Reversal::FindDuringFadeOut);
}

TEST_P(FindOverlay, RefindSameStringAfterDismissalShowsHoles)
{
    enum class Variant : uint8_t { StoppedChildAfterFadeOut, StoppedMainFrameAfterFadeOut, AfterFindWithoutOverlay };
    for (auto variant : { Variant::StoppedChildAfterFadeOut, Variant::StoppedMainFrameAfterFadeOut, Variant::AfterFindWithoutOverlay }) {
        SCOPED_TRACE(static_cast<int>(variant));
        FindTestPage page { mainAndChildFrameWithOneChildMatch(), GetParam(), configurationWithFindOverlayInUIProcess(true) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];

        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
        auto matchRects { unselectedMatchRects(webView, @"hello", { { }, { 0 } }) };
        EXPECT_EQ(matchRects.size(), 2u);
        EXPECT_TRUE(Util::waitFor([&] {
            return showsHoles(webView, matchRects);
        }));

        {
            std::optional<StoppedProcess> stoppedProcess;
            if (variant == Variant::StoppedChildAfterFadeOut && hasOwnProcess(webView, { 0 }))
                stoppedProcess.emplace(processIdentifier(webView, { 0 }));
            else if (variant == Variant::StoppedMainFrameAfterFadeOut)
                stoppedProcess.emplace(processIdentifier(webView, { }));

            if (variant == Variant::AfterFindWithoutOverlay) {
                [webView _findString:@"hello" options:findOptionsWithoutOverlay maxCount:1000];
                ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
            } else
                [webView _hideFindUI];
            Vector<OpacitySample> samples;
            EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
            [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        }

        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), variant == Variant::AfterFindWithoutOverlay ? 3 : 2));
        EXPECT_EQ([findDelegate matchCount], 3u);
        EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
        auto matchRectsAfterRefind { unselectedMatchRects(webView, @"hello", { { }, { 0 } }) };
        EXPECT_EQ(matchRectsAfterRefind.size(), 2u);
        EXPECT_TRUE(Util::waitFor([&] {
            return showsHoles(webView, matchRectsAfterRefind);
        }));
    }
}

TEST_P(FindOverlay, NewFindAfterDismissalShowsNoHolesFromStoppedChild)
{
    loadPage(mainAndChildFrame("world"_s, "hello"_s));
    // The find for "world" selects the first match, so check the hole at the second match.
    CGRect mainMatchRect { textRectInView(webView, { }, @"world", 1) };
    Vector<CGRect> childMatchRects { textRectInView(webView, { 0 }, @"hello", 0), textRectInView(webView, { 0 }, @"hello", 1) };
    auto expectHoleOnlyInMainFrame { [this, &mainMatchRect, &childMatchRects] {
        stableRedValues(webView, { mainDimPoint, childDimPoint });
        EXPECT_TRUE(Util::waitFor([&] {
            return WindowCapture { webView }.showsHole(mainMatchRect);
        }));
        WindowCapture capture { webView };
        for (auto& rect : childMatchRects)
            EXPECT_LE(capture.maximumRed(CGRectInset(rect, 1, 1)), dimOverWhite + 4) << "child frame match at (" << rect.origin.x << ", " << rect.origin.y << ")";
    } };

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], 2u);
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(childMatchRects[1]);
    }));

    {
        std::optional<StoppedProcess> stoppedChild;
        if (hasOwnProcess(webView, { 0 }))
            stoppedChild.emplace(processIdentifier(webView, { 0 }));

        [webView _hideFindUI];
        Vector<OpacitySample> samples;
        EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));

        [webView _findString:@"world" options:overlayFindOptions maxCount:1000];
        EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
        expectHoleOnlyInMainFrame();
    }

    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    EXPECT_EQ([findDelegate matchCount], 2u);
    [webView waitForNextPresentationUpdate];
    expectHoleOnlyInMainFrame();
}

TEST_P(FindOverlay, FindStringMatchesDuringFadeOutKeepsHolesForNextFind)
{
    FindTestPage page { mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configurationWithFindOverlayInUIProcess(true) };
    TestWKWebView *webView { page.webView() };
    FindCAPITester find { webView };
    NSUInteger rootCountWithMatches { GetParam() == SiteIsolation::On ? 2u : 1u };

    EXPECT_TRUE(find.findString(@"hello", kWKFindOptionsCaseInsensitive | kWKFindOptionsWrapAround | kWKFindOptionsShowOverlay).found);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    RetainPtr containerLayer { findOverlayContainerLayer(webView) };
    ASSERT_TRUE(containerLayer);

    pauseFindOverlayFade(containerLayer.get());
    [webView _hideFindUI];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView _findMatchRectsByFrameForTesting] count];
    }));
    find.findStringMatches(@"hello", kWKFindOptionsCaseInsensitive | kWKFindOptionsShowOverlay, 100);
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _findMatchRectsByFrameForTesting] count] == rootCountWithMatches;
    }));

    resumeFindOverlayFade(containerLayer.get());
    Vector<OpacitySample> samples;
    EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedIn));
    EXPECT_EQ([[webView _findMatchRectsByFrameForTesting] count], rootCountWithMatches);

    EXPECT_TRUE(find.findString(@"hello", kWKFindOptionsCaseInsensitive | kWKFindOptionsWrapAround | kWKFindOptionsShowOverlay).found);
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
    auto matchRects { unselectedMatchRects(webView, @"hello", { { }, { 0 } }) };
    EXPECT_EQ(matchRects.size(), 3u);
    EXPECT_TRUE(Util::waitFor([&] {
        return showsHoles(webView, matchRects);
    }));
}

TEST_P(FindOverlay, StepThroughFramesKeepsOverlayStatic)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s));

    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

    Vector<OpacitySample> samples;
    for (NSUInteger step = 2; step <= 5; ++step) {
        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
        EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, [&](auto&) {
            return [findDelegate callbackCount] >= step;
        }));
        EXPECT_GT([findDelegate matchCount], 0u) << "step " << step;
        auto matchRects { unselectedMatchRects(webView, @"hello", { { }, { 0 } }) };
        EXPECT_EQ(matchRects.size(), 3u) << "step " << step;
        EXPECT_TRUE(Util::waitFor([&] {
            samples.append(findOverlayOpacitySample(webView));
            return showsHoles(webView, matchRects);
        })) << "step " << step;
    }
    auto firstChange { std::ranges::find_if_not(samples, isShownWithoutFade) };
    EXPECT_EQ(firstChange, samples.end()) << "sample " << (firstChange - samples.begin()) << " of " << samples.size();
}

TEST_P(FindOverlay, OverlayStaysUntilProcessSwapCommits)
{
    auto nextPage { makeString(matchStyle, "<p style='left: 20px; top: 20px'>next</p>"_s) };
    loadPage(mainAndChildFrame("hello"_s, "hello"_s), configurationWithFindOverlayInUIProcess(true), htmlResources({ { "/next"_s, nextPage } }));
    CGRect mainMatchRect { textRectInView(webView, { }, @"hello", 1) };

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_TRUE(waitForFindOverlayLayer(webView, [](auto& layer) {
        return isShownAfterFadingIn(layer) && layer.tileContentsByteCount;
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(mainMatchRect);
    }));
    RetainPtr overlayLayers { findOverlayLayersHeldWeakly(webView) };
    EXPECT_GT(liveLayerCount(overlayLayers.get()), 3u);
    pid_t mainFrameProcessIdentifier { processIdentifier(webView, { }) };

    RetainPtr navigationDelegate { navigationDelegateAllowingAnyCertificate(webView) };
    BlockPtr<void(WKNavigationResponsePolicy)> decideResponsePolicy;
    [navigationDelegate setDecidePolicyForNavigationResponse:makeBlockPtr([&](WKNavigationResponse *, void (^decisionHandler)(WKNavigationResponsePolicy)) {
        decideResponsePolicy = makeBlockPtr(decisionHandler);
    }).get()];
    bool didFinishNavigation { false };
    [navigationDelegate setDidFinishNavigation:makeBlockPtr([&](WKWebView *, WKNavigation *) {
        didFinishNavigation = true;
    }).get()];
    [webView evaluateJavaScript:@"location.href = 'https://c.com/next'" completionHandler:nil];
    ASSERT_TRUE(Util::waitFor([&] {
        return !!decideResponsePolicy;
    }));

    expectPageDimmed(webView);
    EXPECT_TRUE(WindowCapture { webView }.showsHole(mainMatchRect));
    auto layers { findOverlayLayerStates(webView) };
    ASSERT_EQ(layers.size(), 1u);
    EXPECT_EQ(layers[0].opacity, 1);
    EXPECT_EQ(layers[0].presentationOpacity, 1);

    decideResponsePolicy(WKNavigationResponsePolicyAllow);
    Vector<OpacitySample> samples;
    EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, [](auto& sample) {
        return !sample.layerCount;
    }));
    EXPECT_TRUE(std::ranges::all_of(samples, [](auto& sample) {
        return !sample.layerCount || (sample.opacity == 1 && sample.presentationOpacity == 1);
    }));

    Util::run(&didFinishNavigation);
    [webView waitForNextPresentationUpdate];
    EXPECT_NE(processIdentifier(webView, { }), mainFrameProcessIdentifier);
    EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
    expectPageUndimmed(webView);
    EXPECT_TRUE(Util::waitFor([&] {
        return !liveLayerCount(overlayLayers.get());
    }));
}

TEST_P(FindOverlay, CloseDuringFadeReleasesOverlay)
{
    enum class Variant : uint8_t { DuringFadeOut, DuringFadeIn };
    for (auto variant : { Variant::DuringFadeOut, Variant::DuringFadeIn }) {
        SCOPED_TRACE(static_cast<int>(variant));
        FindTestPage page { mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configurationWithFindOverlayInUIProcess(true) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];

        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        Vector<OpacitySample> samples;
        if (variant == Variant::DuringFadeOut) {
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
            EXPECT_TRUE(waitForFindOverlayLayer(webView, [](auto& layer) {
                return isShownAfterFadingIn(layer) && layer.tileContentsByteCount;
            }));
            @autoreleasepool {
                [webView _hideFindUI];
            }
            ASSERT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, [](auto& sample) {
                return isFadingOut(sample) && sample.presentationOpacity < 0.9;
            }));
        } else {
            ASSERT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, [](auto& sample) {
                return sample.layerCount == 1 && sample.opacity == 1 && sample.presentationOpacity > 0 && sample.presentationOpacity < 0.9;
            }));
        }
        EXPECT_GT(samples.last().presentationOpacity, 0);
        RetainPtr overlayLayers { findOverlayLayersHeldWeakly(webView) };
        EXPECT_GT(liveLayerCount(overlayLayers.get()), 2u);

        @autoreleasepool {
            [webView _close];
        }
        Util::spinRunLoop();
        EXPECT_TRUE(Util::waitFor([&] {
            return !liveLayerCount(overlayLayers.get());
        }));
    }
}

TEST_P(FindOverlay, CountWithShowOverlayShowsOverlay)
{
    static constexpr auto countFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay) };
    enum class Variant : uint8_t { Matches, NoMatches, FailedFindThenCount, FailedFindThenCountWithStoppedChild };
    for (auto variant : { Variant::Matches, Variant::NoMatches, Variant::FailedFindThenCount, Variant::FailedFindThenCountWithStoppedChild }) {
        SCOPED_TRACE(static_cast<int>(variant));
        FindTestPage page { mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configurationWithFindOverlayInUIProcess(true) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        CGRect mainMatchRect { textRectInView(webView, { }, @"hello", 1) };
        CGRect childMatchRect { textRectInView(webView, { 0 }, @"hello", 1) };
        bool findsFirst { variant == Variant::FailedFindThenCount || variant == Variant::FailedFindThenCountWithStoppedChild };
        NSString *query { variant == Variant::Matches ? @"hello" : @"goodbye" };

        {
            // A stopped child frame's process resumes only after the main frame's process has replied to the find and the count.
            std::optional<StoppedProcess> stoppedChild;
            if (variant == Variant::FailedFindThenCountWithStoppedChild && hasOwnProcess(webView, { 0 }))
                stoppedChild.emplace(processIdentifier(webView, { 0 }));
            if (findsFirst)
                [webView _findString:query options:safariFindOptions maxCount:1000];
            [webView _countStringMatches:query options:countFindOptions maxCount:1000];
            if (stoppedChild)
                [webView objectByEvaluatingJavaScript:@"true"];
        }

        if (findsFirst) {
            EXPECT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
            EXPECT_EQ([findDelegate matchCount], 0u);
        }
        EXPECT_TRUE(Util::waitFor([&] {
            return [findDelegate countCallbackCount] >= 1;
        }));
        EXPECT_EQ([findDelegate countedMatchCount], variant == Variant::Matches ? 4u : 0u);

        bool didFadeIn { waitForFindOverlayToFadeIn(webView) };
        EXPECT_TRUE(didFadeIn);
        if (!didFadeIn)
            continue;
        expectPageDimmed(webView);
        if (variant == Variant::Matches) {
            auto matchRects { unselectedMatchRects(webView, @"hello", { { }, { 0 } }) };
            EXPECT_EQ(matchRects.size(), 4u);
            EXPECT_TRUE(Util::waitFor([&] {
                return showsHoles(webView, matchRects);
            }));
            continue;
        }
        WindowCapture capture { webView };
        EXPECT_LE(capture.maximumRed(CGRectInset(mainMatchRect, 1, 1)), dimOverWhite + 4);
        EXPECT_LE(capture.maximumRed(CGRectInset(childMatchRect, 1, 1)), dimOverWhite + 4);
    }
}

TEST_P(FindOverlay, DisplayNoneChildOnlyMatchShowsNoOverlay)
{
    loadPage(mainAndDisplayNoneChildFrame("nothing"_s, "hello"_s));

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    Vector<OpacitySample> samples;
    ASSERT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, [&](auto&) {
        return [findDelegate callbackCount] >= 1;
    }));
    auto samplingEnd { MonotonicTime::now() + 300_ms };
    sampleFindOverlayOpacityUntil(webView, samples, [&](auto&) {
        return MonotonicTime::now() >= samplingEnd;
    });
    EXPECT_TRUE(std::ranges::none_of(samples, [](auto& sample) {
        return sample.layerCount;
    }));
    EXPECT_EQ([findDelegate matchCount], 0u);
    EXPECT_EQ(FindStateSnapshot::capture(webView).framesWithSelection(), Vector<Vector<unsigned>> { });

    [webView waitForNextPresentationUpdate];
    waitForRenderingUpdateInMainFrame(webView);
    EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
    Vector<CGPoint> points { mainDimPoint, childDimPoint, { 300, 200 } };
    auto values { stableRedValues(webView, points) };
    ASSERT_EQ(values.size(), points.size());
    for (size_t i = 0; i < points.size(); ++i)
        EXPECT_EQ(values[i], 255) << "at (" << points[i].x << ", " << points[i].y << ")";
}

TEST_P(FindOverlay, UncompositedChildFrameMatchDimsPage)
{
    enum class ChildFrame : bool { ZeroSize, VisibilityHidden };
    for (auto childFrame : { ChildFrame::ZeroSize, ChildFrame::VisibilityHidden }) {
        SCOPED_TRACE(childFrame == ChildFrame::ZeroSize ? "zero-size frame" : "visibility: hidden frame");
        auto root { mainAndChildFrame("nothing"_s, "hello"_s) };
        root.children[0].iframeAttributes = childFrame == ChildFrame::ZeroSize ? "width='0' height='0' style='border: none'"_s : "style='visibility: hidden; position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s;
        FindTestPage page { root, GetParam() };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        if (GetParam() == SiteIsolation::On)
            ASSERT_TRUE(hasOwnProcess(webView, { 0 }));

        // The child frame has no layer, but the iframe has a renderer, so the find matches text in the child frame.
        Vector<NSString *> strings { @"hello", @"nothing", @"hello" };
        for (size_t index = 0; index < strings.size(); ++index) {
            SCOPED_TRACE(index);
            [webView _findString:strings[index] options:safariFindOptions maxCount:1000];
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), index + 1));
            EXPECT_EQ([findDelegate matchCount], 2u);
            if (GetParam() == SiteIsolation::On && index)
                EXPECT_TRUE(isShownWithoutFade(findOverlayOpacitySample(webView)));

            EXPECT_TRUE(waitUntil(MonotonicTime::now() + 10_s, [&] {
                auto values { windowRedValues(webView, { mainDimPoint, childDimPoint }) };
                return values.size() == 2 && values[0] <= dimOverWhite + 2 && values[1] <= dimOverWhite + 4;
            }));
            expectPageDimmed(webView);
            EXPECT_EQ(findOverlayLayerStates(webView).size(), GetParam() == SiteIsolation::On ? 1u : 0u);
        }
    }
}

TEST_P(FindOverlay, DisplayNoneFrameMatchInSharedProcessShowsNoOverlay)
{
    auto root { withOtherChildFrame(mainAndChildFrame("world"_s, "help"_s)) };
    root.children[1].body = makeString(matchStyle, "<p style='left: 20px; top: 20px'>hello</p>"_s);
    root.children[1].iframeAttributes = "style='display: none; position: absolute; left: 550px; top: 150px; width: 200px; height: 200px; border: none'"_s;
    loadPage(root);
    RetainPtr renderedChildFrame { frameInfo(webView, { 0 }) };
    if (GetParam() == SiteIsolation::On) {
        ASSERT_TRUE(hasOwnProcess(webView, { 1 }));
        ASSERT_EQ(processIdentifier(webView, { 0 }), processIdentifier(webView, { 1 }));
    }

    [webView _findString:@"hel" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    auto matchRects { unselectedMatchRects(webView, @"hel", { { 0 } }) };
    EXPECT_TRUE(Util::waitFor([&] {
        return showsHoles(webView, matchRects);
    }));

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    Vector<OpacitySample> samples;
    EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
    expectSingleFadeOut(samples);
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    EXPECT_EQ([findDelegate matchCount], 0u);
    [webView objectByEvaluatingJavaScript:@"true" inFrame:renderedChildFrame.get()];
    expectNoFindOverlayAfterRenderingUpdate(webView);
}

TEST_P(FindOverlay, RapidFindsEndWithoutOverlayWhenLastQueryFails)
{
    loadPage(mainAndChildFrame("world"_s, "help"_s), configurationWithFindOverlayInUIProcess(true, WithInternals::Yes));

    NSArray<NSString *> *queries { findQueryPrefixesWhileChildFrameIsStopped(webView, [&](bool childFrameIsStopped) {
        [webView objectByEvaluatingJavaScript:@"true"];
        if (childFrameIsStopped)
            EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
    }) };

    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), queries.count));
    EXPECT_EQ([findDelegate matchCount], 0u);
    EXPECT_WK_STREQ(queries.lastObject, [findDelegate lastString]);
    EXPECT_TRUE(Util::waitFor([&] {
        return showsNoFindOverlay(webView);
    }));

    expectPageUndimmed(webView);
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
    EXPECT_TRUE(CGRectIsNull(FindStateSnapshot::capture(webView).textIndicatorRect));
}

TEST_P(FindOverlay, FailureOfEarlierFindKeepsOverlayOfNewerFind)
{
    loadPage(mainAndChildFrame("hello"_s, "nothing"_s));
    CGRect unselectedMatchRect { textRectInView(webView, { }, @"hello", 1) };

    {
        std::optional<StoppedProcess> stoppedChild;
        if (hasOwnProcess(webView, { 0 }))
            stoppedChild.emplace(processIdentifier(webView, { 0 }));
        [webView _findString:@"goodbye" options:overlayFindOptions maxCount:1000];
        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        if (stoppedChild)
            ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    }
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    EXPECT_EQ([findDelegate matchCount], 2u);
    EXPECT_WK_STREQ(@"hello", [findDelegate lastString]);

    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
    Vector<OpacitySample> samples;
    auto samplingEnd { MonotonicTime::now() + 300_ms };
    sampleFindOverlayOpacityUntil(webView, samples, [&](auto&) {
        return MonotonicTime::now() >= samplingEnd;
    });
    auto firstChange { std::ranges::find_if_not(samples, isShownWithoutFade) };
    EXPECT_EQ(firstChange, samples.end()) << "sample " << (firstChange - samples.begin()) << " of " << samples.size();
    EXPECT_TRUE(Util::waitFor([&] {
        return WindowCapture { webView }.showsHole(unselectedMatchRect);
    }));
}

TEST_P(FindOverlay, TextFinderMatchesShowHolesUnderOneDim)
{
    FindTestPage page { mainAndChildFrame("hello"_s, "hello"_s), GetParam(), findOverlayConfiguration() };
    TestWKWebView *webView { page.webView() };
    [webView _setUsePlatformFindUI:NO];
    auto matchRects { unselectedMatchRects(webView, @"hello", { { }, { 0 } }) };
    ASSERT_EQ(matchRects.size(), 4u);

    EXPECT_EQ(textFinderMatchCount(webView, @"hello", NSUIntegerMax), 4u);

    Vector<std::pair<int, int>> samples;
    ASSERT_TRUE(Util::waitFor([&] {
        auto values { windowRedValues(webView, { mainDimPoint, childDimPoint }) };
        if (values.size() == 2)
            samples.append({ values[0], values[1] });
        auto layers { findOverlayLayerStates(webView) };
        return layers.size() == 1 && isShownAfterFadingIn(layers[0]);
    }));
    for (auto [mainValue, childValue] : samples) {
        EXPECT_GE(childValue, 190);
        EXPECT_NEAR(mainValue, childValue, 4);
    }

    expectPageDimmed(webView);
    EXPECT_TRUE(Util::waitFor([&] {
        return showsHoles(webView, matchRects);
    }));
}

TEST_P(FindOverlay, FindStringMatchesMissKeepsHolesUntilAnotherProcessMatches)
{
    enum class Variant : uint8_t { NothingMatches, ChildFrameRepliesFirst, ChildFrameRepliesLast };
    for (auto variant : { Variant::NothingMatches, Variant::ChildFrameRepliesFirst, Variant::ChildFrameRepliesLast }) {
        SCOPED_TRACE(static_cast<int>(variant));
        FindTestPage page { mainAndChildFrame("help"_s, "hello"_s), GetParam(), findOverlayConfiguration() };
        TestWKWebView *webView { page.webView() };
        [webView _setUsePlatformFindUI:NO];
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        RetainPtr mainFrame { frameInfo(webView, { }) };
        RetainPtr childFrame { frameInfo(webView, { 0 }) };
        pid_t mainFrameProcessIdentifier { processIdentifier(webView, { }) };
        pid_t childFrameProcessIdentifier { processIdentifier(webView, { 0 }) };
        bool childFrameHasOwnProcess { childFrameProcessIdentifier != mainFrameProcessIdentifier };
        if (GetParam() == SiteIsolation::On)
            ASSERT_TRUE(childFrameHasOwnProcess);

        [webView _findString:@"hel" options:overlayFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
        ASSERT_TRUE(Util::waitFor([&] {
            return findMatchRectCount(webView, mainFrame.get()) && (!childFrameHasOwnProcess || findMatchRectCount(webView, childFrame.get()));
        }));
        NSUInteger mainFrameMatchRectCount { findMatchRectCount(webView, mainFrame.get()) };

        // The result collector runs before the commit that updates the main frame's stored rects.
        bool didFindMatches { false };
        std::optional<NSUInteger> mainFrameMatchRectCountAtReply;
        auto findEveryMatch { [webView, &mainFrameMatchRectCountAtReply, &mainFrame, &didFindMatches](NSString *string) {
            [webView findMatchesForString:string relativeToMatch:nil findOptions:noTextFinderOptions maxResults:NSUIntegerMax resultCollector:makeBlockPtr([&](NSArray *, BOOL) {
                mainFrameMatchRectCountAtReply = findMatchRectCount(webView, mainFrame.get());
                didFindMatches = true;
            }).get()];
        } };

        Vector<OpacitySample> samples;
        switch (variant) {
        case Variant::NothingMatches:
            findEveryMatch(@"goodbye");
            Util::run(&didFindMatches);
            EXPECT_EQ(mainFrameMatchRectCountAtReply, mainFrameMatchRectCount);
            EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
            expectSingleFadeOut(samples);
            continue;
        case Variant::ChildFrameRepliesFirst: {
            // The alert and the stopped child frame keep both processes from committing, so only the UI process can clear the main frame's stored rects.
            RetainPtr uiDelegate { adoptNS([TestUIDelegate new]) };
            BlockPtr<void()> dismissAlert;
            [uiDelegate setRunJavaScriptAlertPanelWithMessage:makeBlockPtr([&](WKWebView *, NSString *, WKFrameInfo *, void (^completionHandler)(void)) {
                dismissAlert = makeBlockPtr(completionHandler);
            }).get()];
            [webView setUIDelegate:uiDelegate.get()];
            CGRect clearedMainFrameMatchRect { CGRectInset(textRectInView(webView, { }, @"help", 1), 1, 1) };
            NSUInteger childFrameReceivedCount { receivedFindOverlayDataCount(webView, childFrame.get()) };
            std::optional<StoppedProcess> stoppedMainFrame;
            std::optional<StoppedProcess> stoppedChildFrame;
            if (childFrameHasOwnProcess)
                stoppedMainFrame.emplace(mainFrameProcessIdentifier);
            findEveryMatch(@"hello");
            if (stoppedMainFrame) {
                EXPECT_TRUE(sampleFindOverlayOpacityUntilProcessesReply(webView, samples, { childFrame }));
                EXPECT_TRUE(Util::waitFor([&] {
                    return receivedFindOverlayDataCount(webView, childFrame.get()) > childFrameReceivedCount;
                }));
                stoppedChildFrame.emplace(childFrameProcessIdentifier);
                [webView evaluateJavaScript:@"alert('')" completionHandler:nil];
            }
            stoppedMainFrame = std::nullopt;
            Util::run(&didFindMatches);
            EXPECT_EQ(mainFrameMatchRectCountAtReply, childFrameHasOwnProcess ? 0u : mainFrameMatchRectCount);
            if (childFrameHasOwnProcess) {
                EXPECT_TRUE(Util::waitFor([&] {
                    return !!dismissAlert;
                }));
                EXPECT_TRUE(Util::waitFor([&] {
                    return WindowCapture { webView }.maximumRed(clearedMainFrameMatchRect) <= dimOverWhite + 4;
                }));
                stoppedChildFrame = std::nullopt;
                if (dismissAlert)
                    dismissAlert();
            }
            break;
        }
        case Variant::ChildFrameRepliesLast: {
            // The alert keeps the main frame's process from committing until the child frame has replied.
            RetainPtr uiDelegate { adoptNS([TestUIDelegate new]) };
            BlockPtr<void()> dismissAlert;
            [uiDelegate setRunJavaScriptAlertPanelWithMessage:makeBlockPtr([&](WKWebView *, NSString *, WKFrameInfo *, void (^completionHandler)(void)) {
                dismissAlert = makeBlockPtr(completionHandler);
            }).get()];
            [webView setUIDelegate:uiDelegate.get()];
            std::optional<StoppedProcess> stoppedChildFrame;
            std::optional<StoppedProcess> stoppedMainFrame;
            if (childFrameHasOwnProcess) {
                stoppedChildFrame.emplace(childFrameProcessIdentifier);
                stoppedMainFrame.emplace(mainFrameProcessIdentifier);
            }
            findEveryMatch(@"hello");
            if (stoppedMainFrame)
                [webView evaluateJavaScript:@"alert('')" completionHandler:nil];
            NSUInteger mainFrameReceivedCount { receivedFindOverlayDataCount(webView, mainFrame.get()) };
            stoppedMainFrame = std::nullopt;
            if (childFrameHasOwnProcess) {
                EXPECT_TRUE(Util::waitFor([&] {
                    return !!dismissAlert;
                }));
                EXPECT_EQ(findMatchRectCount(webView, mainFrame.get()), mainFrameMatchRectCount);
            }
            stoppedChildFrame = std::nullopt;
            Util::run(&didFindMatches);
            if (childFrameHasOwnProcess) {
                EXPECT_EQ(mainFrameMatchRectCountAtReply, 0u);
                EXPECT_EQ(receivedFindOverlayDataCount(webView, mainFrame.get()), mainFrameReceivedCount);
            } else
                EXPECT_EQ(mainFrameMatchRectCountAtReply, mainFrameMatchRectCount);
            if (dismissAlert)
                dismissAlert();
            break;
        }
        }

        samples.clear();
        EXPECT_TRUE(sampleFindOverlayOpacityUntilNextPresentationUpdate(webView, samples));
        EXPECT_TRUE(std::ranges::all_of(samples, isShownWithoutFade));
        auto childMatchRects { unselectedMatchRects(webView, @"hello", { { 0 } }) };
        EXPECT_EQ(childMatchRects.size(), 2u);
        EXPECT_TRUE(Util::waitFor([&] {
            return showsHoles(webView, childMatchRects);
        }));
        if (variant == Variant::ChildFrameRepliesLast) {
            CGRect clearedMainFrameMatchRect { CGRectInset(textRectInView(webView, { }, @"help", 1), 1, 1) };
            EXPECT_TRUE(Util::waitFor([&] {
                return WindowCapture { webView }.maximumRed(clearedMainFrameMatchRect) <= dimOverWhite + 4;
            }));
        }
    }
}

TEST_P(FindOverlay, FindStringMatchesReplyAfterNewerCountKeepsHoles)
{
    loadPage(mainAndChildFrame("help"_s, "hello"_s), findOverlayConfiguration());
    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    bool childFrameHasOwnProcess { hasOwnProcess(webView, { 0 }) };
    if (GetParam() == SiteIsolation::On)
        ASSERT_TRUE(childFrameHasOwnProcess);

    [webView _findString:@"hel" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    if (!childFrameHasOwnProcess)
        return;

    ASSERT_TRUE(Util::waitFor([&] {
        return findMatchRectCount(webView, childFrame.get());
    }));
    NSUInteger childFrameMatchRectCount { findMatchRectCount(webView, childFrame.get()) };

    auto childFrameMatchRectCountAfterReplies { Box<std::optional<NSUInteger>>::create() };
    {
        StoppedProcess stoppedChild { processIdentifier(webView, { 0 }) };
        findStringMatches(webView, @"help", findStringMatchesOptions);
        [webView _countStringMatches:@"hello" options:overlayFindOptions maxCount:1000];
        [webView evaluateJavaScript:@"true" inFrame:childFrame.get() completionHandler:makeBlockPtr([webView = webView, childFrame, childFrameMatchRectCountAfterReplies](id, NSError *) {
            *childFrameMatchRectCountAfterReplies = findMatchRectCount(webView, childFrame.get());
        }).get()];
    }
    EXPECT_TRUE(Util::waitFor([&] {
        return childFrameMatchRectCountAfterReplies->has_value();
    }));
    EXPECT_EQ(*childFrameMatchRectCountAfterReplies, childFrameMatchRectCount);

    Vector<OpacitySample> samples;
    EXPECT_TRUE(sampleFindOverlayOpacityUntilNextPresentationUpdate(webView, samples));
    EXPECT_TRUE(std::ranges::all_of(samples, isShownWithoutFade));
    auto childMatchRects { unselectedMatchRects(webView, @"hello", { { 0 } }) };
    EXPECT_EQ(childMatchRects.size(), 2u);
    EXPECT_TRUE(Util::waitFor([&] {
        return showsHoles(webView, childMatchRects);
    }));
}

TEST_P(FindOverlay, FindStringMatchesCrashedChildCompletes)
{
    loadPage(mainAndChildFrame("nothing"_s, "hello"_s), findOverlayConfiguration());
    RetainPtr mainFrame { frameInfo(webView, { }) };
    bool childFrameCrashes { hasOwnProcess(webView, { 0 }) };
    pid_t childProcessIdentifier { processIdentifier(webView, { 0 }) };
    if (GetParam() == SiteIsolation::On)
        ASSERT_TRUE(childFrameCrashes);

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

    if (!childFrameCrashes) {
        findStringMatches(webView, @"hello", findStringMatchesOptions);
        Vector<OpacitySample> samples;
        EXPECT_TRUE(sampleFindOverlayOpacityUntilProcessesReply(webView, samples, { mainFrame }));
        EXPECT_TRUE(std::ranges::all_of(samples, isShownWithoutFade));
        return;
    }

    {
        StoppedProcess stoppedChild { childProcessIdentifier };
        findStringMatches(webView, @"hello", findStringMatchesOptions);
        Vector<OpacitySample> samples;
        EXPECT_TRUE(sampleFindOverlayOpacityUntilProcessesReply(webView, samples, { mainFrame }));
        EXPECT_TRUE(std::ranges::all_of(samples, isShownWithoutFade));

        kill(childProcessIdentifier, SIGKILL);
        EXPECT_TRUE(Util::waitFor([&] {
            return kill(childProcessIdentifier, 0) == -1;
        }));
    }

    Vector<OpacitySample> samples;
    EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
    expectSingleFadeOut(samples);
    expectPageUndimmed(webView);
}

TEST_P(FindOverlay, FindStringMatchesMissInEveryProcessFadesOut)
{
    RetainPtr configuration { findOverlayConfiguration() };
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    loadPage(withOtherChildFrame(mainAndChildFrame("hello"_s, "hello"_s)), configuration);
    RetainPtr mainFrame { frameInfo(webView, { }) };
    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    pid_t otherChildProcessIdentifier { processIdentifier(webView, { 1 }) };
    bool otherChildHasOwnProcess { hasOwnProcess(webView, { 1 }) && otherChildProcessIdentifier != processIdentifier(webView, { 0 }) };
    if (GetParam() == SiteIsolation::On)
        ASSERT_TRUE(otherChildHasOwnProcess);

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

    Vector<OpacitySample> samples;
    {
        std::optional<StoppedProcess> stoppedOtherChild;
        if (otherChildHasOwnProcess)
            stoppedOtherChild.emplace(otherChildProcessIdentifier);
        findStringMatches(webView, @"goodbye", findStringMatchesOptions);
        if (stoppedOtherChild) {
            EXPECT_TRUE(sampleFindOverlayOpacityUntilProcessesReply(webView, samples, { mainFrame, childFrame }));
            EXPECT_TRUE(std::ranges::all_of(samples, isShownWithoutFade));
            samples.clear();
        }
    }

    EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
    expectSingleFadeOut(samples);
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    EXPECT_EQ([findDelegate matchCount], 0u);

    Vector<CGPoint> points { mainDimPoint, childDimPoint, { 650, 250 } };
    auto values { stableRedValues(webView, points) };
    ASSERT_EQ(values.size(), points.size());
    for (size_t i = 0; i < points.size(); ++i)
        EXPECT_EQ(values[i], 255) << "at (" << points[i].x << ", " << points[i].y << ")";
}

TEST_P(FindOverlay, FindStringMatchesWithoutOverlayFadesOut)
{
    loadPage(mainAndChildFrameWithOneChildMatch(), findOverlayConfiguration());

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
    auto matchRects { unselectedMatchRects(webView, @"hello", { { }, { 0 } }) };
    EXPECT_EQ(matchRects.size(), 2u);
    EXPECT_TRUE(Util::waitFor([&] {
        return showsHoles(webView, matchRects);
    }));

    {
        std::optional<StoppedProcess> stoppedChild;
        if (hasOwnProcess(webView, { 0 }))
            stoppedChild.emplace(processIdentifier(webView, { 0 }));
        findStringMatches(webView, @"hello", kWKFindOptionsCaseInsensitive | kWKFindOptionsShowFindIndicator);
        Vector<OpacitySample> samples;
        EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
        expectSingleFadeOut(samples);
    }
    expectPageUndimmed(webView);

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
    auto matchRectsAfterRefind { unselectedMatchRects(webView, @"hello", { { }, { 0 } }) };
    EXPECT_EQ(matchRectsAfterRefind.size(), 2u);
    EXPECT_TRUE(Util::waitFor([&] {
        return showsHoles(webView, matchRectsAfterRefind);
    }));
}

TEST_P(FindOverlay, DismissedTextFinderFindShowsNoOverlay)
{
    enum class Variant : uint8_t { HideFindUI, MainFrameLoadWithStoppedChild };
    for (auto variant : { Variant::HideFindUI, Variant::MainFrameLoadWithStoppedChild }) {
        SCOPED_TRACE(static_cast<int>(variant));
        auto nextPage { makeString(matchStyle, "<p style='left: 20px; top: 20px'>next</p>"_s) };
        bool mainFrameMatches { variant == Variant::HideFindUI };
        FindTestPage page { mainAndChildFrame(mainFrameMatches ? "hello"_s : "nothing"_s, "hello"_s), GetParam(), findOverlayConfiguration(), htmlResources({ { "/next"_s, nextPage } }) };
        TestWKWebView *webView { page.webView() };
        [webView _setUsePlatformFindUI:NO];
        RetainPtr childFrame { frameInfo(webView, { 0 }) };
        if (variant == Variant::MainFrameLoadWithStoppedChild && !hasOwnProcess(webView, { 0 }))
            continue;

        bool didFindMatches { false };
        auto findEveryMatch { [webView, &didFindMatches] {
            [webView findMatchesForString:@"hello" relativeToMatch:nil findOptions:noTextFinderOptions maxResults:NSUIntegerMax resultCollector:makeBlockPtr([&](NSArray *, BOOL) {
                didFindMatches = true;
            }).get()];
        } };

        if (variant == Variant::HideFindUI) {
            findEveryMatch();
            [webView _hideFindUI];
            Util::run(&didFindMatches);
            [webView objectByEvaluatingJavaScript:@"true" inFrame:childFrame.get()];
            expectNoFindOverlayAfterRenderingUpdate(webView);
            continue;
        }

        std::optional<HeldNavigationResponse> navigation;
        {
            StoppedProcess stoppedChild { processIdentifier(webView, { 0 }) };
            findEveryMatch();
            [webView objectByEvaluatingJavaScript:@"true"];
            navigation.emplace(webView, @"/next");
        }
        Util::run(&didFindMatches);
        [webView objectByEvaluatingJavaScript:@"true" inFrame:childFrame.get()];
        [CATransaction flush];
        EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
        expectPageUndimmed(webView);

        navigation->cancel();
        expectNoFindOverlayAfterRenderingUpdate(webView);
    }
}

TEST_P(FindOverlay, DisplayNoneChildOnlyMatchShowsNoOverlayForFindStringMatches)
{
    FindTestPage page { mainAndDisplayNoneChildFrame("nothing"_s, "hello"_s), GetParam(), findOverlayConfiguration() };
    TestWKWebView *webView { page.webView() };
    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    if (GetParam() == SiteIsolation::On)
        ASSERT_TRUE(hasOwnProcess(webView, { 0 }));

    findStringMatches(webView, @"hello", findStringMatchesOptions);
    Vector<OpacitySample> samples;
    EXPECT_TRUE(sampleFindOverlayOpacityUntilProcessesReply(webView, samples, { frameInfo(webView, { }), childFrame }));
    EXPECT_TRUE(sampleFindOverlayOpacityUntilNextPresentationUpdate(webView, samples));
    EXPECT_TRUE(std::ranges::none_of(samples, [](auto& sample) {
        return sample.layerCount;
    }));
    expectNoFindOverlayAfterRenderingUpdate(webView);
}

TEST_P(FindOverlay, UncompositedChildFrameNextToDisplayNoneFrameDimsPageForFindStringMatches)
{
    enum class ChildFrame : bool { ZeroSize, VisibilityHidden };
    for (auto childFrame : { ChildFrame::ZeroSize, ChildFrame::VisibilityHidden }) {
        SCOPED_TRACE(childFrame == ChildFrame::ZeroSize ? "zero-size frame" : "visibility: hidden frame");
        auto root { mainAndChildFrame("nothing"_s, "hello"_s) };
        root.children[0].iframeAttributes = childFrame == ChildFrame::ZeroSize ? "width='0' height='0' style='border: none'"_s : "style='visibility: hidden; position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s;
        root.children.append(root.children[0]);
        root.children[1].iframeAttributes = "style='display: none'"_s;
        FindTestPage page { root, GetParam() };
        TestWKWebView *webView { page.webView() };
        if (GetParam() == SiteIsolation::On) {
            ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
            ASSERT_EQ(processIdentifier(webView, { 0 }), processIdentifier(webView, { 1 }));
        }

        findStringMatches(webView, @"hello", findStringMatchesOptions);
        EXPECT_TRUE(waitUntil(MonotonicTime::now() + 10_s, [&] {
            auto values { windowRedValues(webView, { mainDimPoint, childDimPoint }) };
            return values.size() == 2 && values[0] <= dimOverWhite + 2 && values[1] <= dimOverWhite + 4;
        }));
        expectPageDimmed(webView);
        EXPECT_EQ(findOverlayLayerStates(webView).size(), GetParam() == SiteIsolation::On ? 1u : 0u);
    }
}

TEST_P(FindOverlay, TextFinderPlatformFindUIShowsNoWebKitOverlay)
{
    FindTestPage page { mainAndChildFrame("hello"_s, "hello"_s), GetParam(), findOverlayConfiguration() };
    TestWKWebView *webView { page.webView() };
    [webView _setUsePlatformFindUI:YES];
    RetainPtr childFrame { frameInfo(webView, { 0 }) };

    EXPECT_EQ(textFinderMatchCount(webView, @"hello", NSUIntegerMax), 4u);
    [webView objectByEvaluatingJavaScript:@"true" inFrame:childFrame.get()];
    expectNoFindOverlayAfterRenderingUpdate(webView);
}

TEST_P(FindOverlay, MouseDownDismissesOverlay)
{
    enum class Variant : uint8_t { MainFrameContent, ChildFrameContent, ChildFrameScrollbar, RightButton };
    static constexpr std::array variants {
        std::pair { Variant::MainFrameContent, "main frame content" },
        std::pair { Variant::ChildFrameContent, "child frame content" },
        std::pair { Variant::ChildFrameScrollbar, "child frame scrollbar" },
        std::pair { Variant::RightButton, "right button" },
    };
    for (auto [variant, name] : variants) {
        SCOPED_TRACE(name);
        auto root { mainAndChildFrame("hello"_s, "hello"_s) };
        root.children[0].body = makeString(root.children[0].body, "<div style='height: 1000px'></div>"_s);
        FindTestPage page { root, GetParam(), findOverlayConfiguration(true, WithInternals::Yes) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        countMouseEvents(webView, { });
        countMouseEvents(webView, { 0 });

        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_EQ([findDelegate matchCount], 4u);
        ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
        EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
        EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);
        EXPECT_FALSE(CGRectIsNull(installedTextIndicatorRect(webView)));

        CGPoint point { 700, 500 };
        auto pressEventType { NSEventTypeLeftMouseDown };
        auto releaseEventType { NSEventTypeLeftMouseUp };
        switch (variant) {
        case Variant::MainFrameContent:
            break;
        case Variant::ChildFrameContent:
            point = { 400, 400 };
            break;
        case Variant::ChildFrameScrollbar:
            // The child frame's legacy vertical scrollbar track below its thumb.
            point = { 493, 400 };
            break;
        case Variant::RightButton:
            pressEventType = NSEventTypeRightMouseDown;
            releaseEventType = NSEventTypeRightMouseUp;
            break;
        }

        pressMouseButton(webView, point, pressEventType);
        Vector<OpacitySample> samples { findOverlayOpacitySample(webView) };
        bool didStartFadingOut { hasStartedFadingOut(samples.last()) };
        EXPECT_TRUE(didStartFadingOut);
        if (didStartFadingOut)
            EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
        releaseMouseButton(webView, point, releaseEventType);
        if (!didStartFadingOut)
            continue;
        expectSingleFadeOut(samples);

        EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
        EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
        EXPECT_TRUE(CGRectIsNull(installedTextIndicatorRect(webView)));

        switch (variant) {
        case Variant::MainFrameContent:
            EXPECT_EQ(mouseDownEventCount(webView, { }), 1);
            EXPECT_EQ(mouseDownEventCount(webView, { 0 }), 0);
            break;
        case Variant::ChildFrameContent:
            EXPECT_EQ(mouseDownEventCount(webView, { 0 }), 1);
            break;
        case Variant::ChildFrameScrollbar:
            EXPECT_TRUE(Util::waitFor([&] {
                return scrollY(webView, { 0 }) > 0;
            }));
            break;
        case Variant::RightButton:
            EXPECT_EQ(contextMenuEventCount(webView, { }), 1);
            break;
        }

        expectPageUndimmed(webView);
    }
}

TEST_P(FindOverlay, MouseDownDismissesOverlayWhenOnlyChildMatches)
{
    loadPage(mainAndChildFrame("nothing"_s, "hello"_s), findOverlayConfiguration(true, WithInternals::Yes));
    countMouseEvents(webView, { });

    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ([findDelegate matchCount], 2u);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    auto childMatchRects { unselectedMatchRects(webView, @"hello", { { 0 } }) };
    EXPECT_EQ(childMatchRects.size(), 1u);
    EXPECT_TRUE(Util::waitFor([&] {
        return showsHoles(webView, childMatchRects);
    }));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);
    EXPECT_FALSE(CGRectIsNull(installedTextIndicatorRect(webView)));

    static constexpr CGPoint pointOverMainFrame { 700, 500 };
    pressMouseButton(webView, pointOverMainFrame);
    Vector<OpacitySample> samples { findOverlayOpacitySample(webView) };
    bool didStartFadingOut { hasStartedFadingOut(samples.last()) };
    EXPECT_TRUE(didStartFadingOut);
    if (didStartFadingOut)
        EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
    releaseMouseButton(webView, pointOverMainFrame);
    if (!didStartFadingOut)
        return;
    expectSingleFadeOut(samples);

    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
    EXPECT_TRUE(CGRectIsNull(installedTextIndicatorRect(webView)));
    EXPECT_EQ(mouseDownEventCount(webView, { }), 1);
    expectPageUndimmed(webView);
    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView _findMatchRectsByFrameForTesting] count];
    }));
}

TEST_P(FindOverlay, FindAfterMouseDownWhileMainFrameIsBusyShowsOverlay)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s), findOverlayConfiguration(true, WithInternals::Yes));
    countMouseEvents(webView, { });

    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

    {
        StoppedProcess stoppedMainFrame { processIdentifier(webView, { }) };
        CGPoint pointInWindow { [webView convertPoint:CGPointMake(700, 500) toView:nil] };
        [webView mouseDownAtPoint:pointInWindow simulatePressure:NO];
        [webView mouseUpAtPoint:pointInWindow];
        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    }
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    [webView waitForPendingMouseEvents];
    EXPECT_EQ(mouseDownEventCount(webView, { }), 1);
    EXPECT_EQ([findDelegate matchCount], 4u);

    Vector<OpacitySample> samples;
    EXPECT_TRUE(sampleFindOverlayOpacityUntilNextPresentationUpdate(webView, samples));
    EXPECT_TRUE(std::ranges::all_of(samples, isShownWithoutFade));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);
    EXPECT_TRUE(Util::waitFor([&] {
        return !CGRectIsNull(installedTextIndicatorRect(webView));
    }));
}

TEST_P(FindOverlay, MouseDownHeldBehindMoveWhileMainFrameIsBusyDismissesNewerFind)
{
    loadPage(mainAndChildFrame("hello"_s, "hello"_s), findOverlayConfiguration(true, WithInternals::Yes));
    countMouseEvents(webView, { });

    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

    // The UI process holds the press until the move is handled, so the main frame's process gets the find first.
    {
        StoppedProcess stoppedMainFrame { processIdentifier(webView, { }) };
        [webView mouseMoveToPoint:[webView convertPoint:CGPointMake(670, 500) toView:nil] withFlags:0];
        CGPoint pointInWindow { [webView convertPoint:CGPointMake(700, 500) toView:nil] };
        [webView mouseDownAtPoint:pointInWindow simulatePressure:NO];
        [webView mouseUpAtPoint:pointInWindow];
        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    }
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    [webView waitForPendingMouseEvents];
    EXPECT_EQ(mouseDownEventCount(webView, { }), 1);
    EXPECT_EQ([findDelegate matchCount], 4u);

    EXPECT_TRUE(Util::waitFor([&] {
        return showsNoFindOverlay(webView);
    }));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
    EXPECT_TRUE(CGRectIsNull(installedTextIndicatorRect(webView)));
}

TEST_P(FindOverlay, MouseDownOvertakenByNewerRequestHidesFindIndicatorShownWithOverlay)
{
    enum class NewerRequest : bool { Count, FindStringMatches };
    for (auto newerRequest : { NewerRequest::Count, NewerRequest::FindStringMatches }) {
        SCOPED_TRACE(static_cast<int>(newerRequest));
        loadPage(mainAndChildFrame("nothing"_s, "hello"_s), findOverlayConfiguration(true, WithInternals::Yes));
        RetainPtr childFrame { frameInfo(webView, { 0 }) };
        bool childFrameHasOwnProcess { hasOwnProcess(webView, { 0 }) };
        if (GetParam() == SiteIsolation::On)
            ASSERT_TRUE(childFrameHasOwnProcess);

        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
        ASSERT_FALSE(CGRectIsNull(installedTextIndicatorRect(webView)));

        // Both newer requests mark the matches but show no find indicator.
        {
            std::optional<StoppedProcess> stoppedChildFrame;
            if (childFrameHasOwnProcess)
                stoppedChildFrame.emplace([childFrame _processIdentifier]);
            clickWhileMainFrameIsStopped(webView, CGPointMake(700, 500), [&] {
                if (newerRequest == NewerRequest::Count)
                    [webView _countStringMatches:@"hello" options:static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay) maxCount:1000];
                else
                    findStringMatches(webView, @"hello", kWKFindOptionsCaseInsensitive | kWKFindOptionsShowOverlay);
            });
            [webView waitForPendingMouseEvents];
            [webView objectByEvaluatingJavaScript:@"true"];
            EXPECT_TRUE(CGRectIsNull(installedTextIndicatorRect(webView)));
        }

        [webView objectByEvaluatingJavaScript:@"true" inFrame:childFrame.get()];
        EXPECT_TRUE(CGRectIsNull(installedTextIndicatorRect(webView)));
        EXPECT_TRUE(isShownWithoutFade(findOverlayOpacitySample(webView)));
        EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);
    }
}

TEST_P(FindOverlay, MouseDownOnLegacyMainFrameScrollbarKeepsOverlay)
{
    auto root { mainAndChildFrame("hello"_s, "hello"_s) };
    root.body = makeString(root.body, "<div style='height: 3000px'></div>"_s);
    loadPage(root, findOverlayConfiguration(true, WithInternals::Yes));

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

    // The main frame's legacy vertical scrollbar track below its thumb.
    click(webView, CGPointMake(793, 500));
    EXPECT_TRUE(Util::waitFor([&] {
        return scrollY(webView, { }) > 0;
    }));

    Vector<OpacitySample> samples;
    EXPECT_TRUE(sampleFindOverlayOpacityUntilNextPresentationUpdate(webView, samples));
    EXPECT_TRUE(std::ranges::all_of(samples, isShownWithoutFade));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);
}

TEST_P(FindOverlay, MouseDownWithPointerLockKeepsOverlay)
{
    auto root { mainAndChildFrame("hello"_s, "hello"_s) };
    root.body = makeString(root.body, "<div id='target' style='position: absolute; left: 550px; top: 480px; width: 200px; height: 100px'></div>"
        "<script>target.onclick = () => target.requestPointerLock();</script>"_s);
    RetainPtr configuration { findOverlayConfiguration(true, WithInternals::Yes) };
    setFeatureEnabled(configuration.get(), @"PointerLockEnabled", true);
    FindTestPage page { root, GetParam(), configuration };
    TestWKWebView *webView { page.webView() };
    RetainPtr uiDelegate { adoptNS([FindOverlayPointerLockDelegate new]) };
    [webView setUIDelegate:uiDelegate.get()];
    [[webView window] makeKeyWindow];
    [webView focus];
    RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];
    countMouseEvents(webView, { });

    click(webView, CGPointMake(650, 530));
    ASSERT_TRUE(Util::waitFor([&] {
        return [uiDelegate didRequestPointerLock];
    }));
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"document.pointerLockElement === target"] boolValue]);

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

    click(webView, mainDimPoint);
    EXPECT_EQ(mouseDownEventCount(webView, { }), 2);

    Vector<OpacitySample> samples;
    EXPECT_TRUE(sampleFindOverlayOpacityUntilNextPresentationUpdate(webView, samples));
    EXPECT_TRUE(std::ranges::all_of(samples, isShownWithoutFade));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);
    EXPECT_FALSE([uiDelegate didLosePointerLock]);

    [webView objectByEvaluatingJavaScript:@"document.exitPointerLock(); true"];
}

TEST_P(FindOverlay, MouseDownHandledByPageOverlayKeepsOverlay)
{
    static constexpr CGPoint pointOverDocumentOverlay { 650, 300 };
    static constexpr CGPoint pointOutsideDocumentOverlay { 700, 500 };
    auto installDocumentOverlayHandlingPresses { [](TestWKWebView *webView) {
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"(() => {"
            "    const overlay = internals.installMockPageOverlay('document');"
            "    overlay.setFrame(550, 250, 200, 100);"
            "    overlay.setHandlesMousePresses(true);"
            "    return true;"
            "})()"] boolValue]);
        [webView waitForNextPresentationUpdate];
    } };
    for (bool findOverlayInUIProcess : findOverlayInUIProcessValues()) {
        SCOPED_TRACE(findOverlayInUIProcess ? "find overlay in the UI process" : "find overlay in the web process");
        for (auto installOrder : { DocumentOverlayInstallOrder::AfterFind, DocumentOverlayInstallOrder::BeforeFind }) {
            // The last installed page overlay gets a press first, so the web process overlay dismisses find.
            if (!findOverlayInUIProcess && installOrder == DocumentOverlayInstallOrder::BeforeFind)
                continue;
            SCOPED_TRACE(installOrder == DocumentOverlayInstallOrder::AfterFind ? "installed after find" : "installed before find");
            FindTestPage page { mainAndChildFrame("hello"_s, "hello"_s), GetParam(), findOverlayConfiguration(findOverlayInUIProcess, WithInternals::Yes) };
            TestWKWebView *webView { page.webView() };
            RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
            [webView _setFindDelegate:findDelegate.get()];
            countMouseEvents(webView, { });
            if (installOrder == DocumentOverlayInstallOrder::BeforeFind)
                installDocumentOverlayHandlingPresses(webView);

            [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
            Vector<OpacitySample> samples;
            // waitForFindOverlayToFadeIn() fails when a document overlay is above the UI process overlay.
            if (findOverlayInUIProcess)
                ASSERT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedIn));
            else {
                EXPECT_TRUE(Util::waitFor([&] {
                    auto values { windowRedValues(webView, { mainDimPoint }) };
                    return values.size() == 1 && values[0] <= dimOverWhite + 2;
                }));
            }
            if (installOrder == DocumentOverlayInstallOrder::AfterFind)
                installDocumentOverlayHandlingPresses(webView);
            if (findOverlayInUIProcess)
                ASSERT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, isShownWithoutFade));

            click(webView, pointOverDocumentOverlay);
            EXPECT_EQ(mouseDownEventCount(webView, { }), 0);
            EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
            EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);
            if (findOverlayInUIProcess) {
                samples.clear();
                EXPECT_TRUE(sampleFindOverlayOpacityUntilNextPresentationUpdate(webView, samples));
                EXPECT_TRUE(std::ranges::all_of(samples, isShownWithoutFade));
            } else
                expectPageDimmed(webView);

            click(webView, pointOutsideDocumentOverlay);
            EXPECT_EQ(mouseDownEventCount(webView, { }), 1);
            EXPECT_TRUE(Util::waitFor([&] {
                return !textMatchMarkerCount(webView, { }) && !textMatchMarkerCount(webView, { 0 });
            }));
            if (findOverlayInUIProcess)
                EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
            else {
                EXPECT_TRUE(Util::waitFor([&] {
                    auto values { windowRedValues(webView, { mainDimPoint }) };
                    return values.size() == 1 && values[0] == 255;
                }));
            }
            expectPageUndimmed(webView);
        }
    }
}

void FindOverlay::checkMouseDownForElementSelectionKeepsOverlay(ElementSelectionPress press)
{
    static constexpr CGPoint pointOverChildFrame { 400, 400 };
    static constexpr CGPoint pointOverMainFrame { 700, 500 };
    bool pressIsInChildFrame { press == ElementSelectionPress::ChildFrame };
    CGPoint pressPoint { pressIsInChildFrame ? pointOverChildFrame : pointOverMainFrame };
    for (bool findOverlayInUIProcess : findOverlayInUIProcessValues()) {
        SCOPED_TRACE(findOverlayInUIProcess ? "find overlay in the UI process" : "find overlay in the web process");
        RetainPtr configuration { findOverlayConfiguration(findOverlayInUIProcess, WithInternals::Yes) };
        [configuration preferences]._developerExtrasEnabled = YES;
        FindTestPage page { mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configuration };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        countMouseEvents(webView, { });

        [[webView _inspector] toggleElementSelection];
        ASSERT_TRUE(Util::waitFor([&] {
            return [[webView _inspector] isElementSelectionActive];
        }));

        [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        if (findOverlayInUIProcess)
            ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
        else {
            EXPECT_TRUE(Util::waitFor([&] {
                auto values { windowRedValues(webView, { mainDimPoint }) };
                return values.size() == 1 && values[0] <= dimOverWhite + 2;
            }));
        }

        [webView mouseMoveToPoint:[webView convertPoint:pressPoint toView:nil] withFlags:0];
        [webView waitForPendingMouseEvents];
        click(webView, pressPoint);
        // With site isolation, a press over the child frame may not end element selection.
        if (!pressIsInChildFrame) {
            EXPECT_TRUE(Util::waitFor([&] {
                return ![[webView _inspector] isElementSelectionActive];
            }));
        }
        EXPECT_EQ(mouseDownEventCount(webView, { }), 0);
        EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
        EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);
        if (findOverlayInUIProcess) {
            Vector<OpacitySample> samples;
            EXPECT_TRUE(sampleFindOverlayOpacityUntilNextPresentationUpdate(webView, samples));
            EXPECT_TRUE(std::ranges::all_of(samples, isShownWithoutFade));
        }

        [[webView _inspector] close];
    }
}

// One test per press target because one test with both comes close to the test timeout in Debug builds.
TEST_P(FindOverlay, MouseDownForElementSelectionKeepsOverlay)
{
    checkMouseDownForElementSelectionKeepsOverlay(ElementSelectionPress::MainFrame);
}

TEST_P(FindOverlay, MouseDownForElementSelectionInChildFrameKeepsOverlay)
{
    checkMouseDownForElementSelectionKeepsOverlay(ElementSelectionPress::ChildFrame);
}

TEST_P(FindOverlay, MouseDownAfterFindWithoutOverlayKeepsHighlights)
{
    static constexpr auto highlightFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowHighlight) };
    loadPage(mainAndChildFrame("hello"_s, "hello"_s), findOverlayConfiguration(true, WithInternals::Yes));

    [webView _findString:@"hello" options:overlayFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    [webView _findString:@"hello" options:highlightFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    Vector<OpacitySample> samples;
    EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView, samples, hasFadedOut));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);

    click(webView, CGPointMake(700, 500));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);
    EXPECT_TRUE(showsNoFindOverlay(webView));
}

TEST_P(FindOverlay, FindIndicatorHidesAfterMatchMoves)
{
    enum class Variant : uint8_t { ScrollPastMatch, ScrollByLessThanViewport, WheelScroll, InsertAboveMatch };
    static constexpr std::array variants {
        std::pair { Variant::ScrollPastMatch, "script scroll past the match" },
        std::pair { Variant::ScrollByLessThanViewport, "script scroll by less than the viewport" },
        std::pair { Variant::WheelScroll, "wheel scroll" },
        std::pair { Variant::InsertAboveMatch, "content inserted above the match" },
    };
    static constexpr auto body { "<style>body { margin: 0; font: 16px/20px monospace } p { margin: 0 }</style>"
        "<div style='height: 200px'></div><p>abcd abcd abcd abcd abcd abcd abcd abcd abcd abcd abcd abcd abcd abcd</p>"
        "<p id='match'>hello</p><div style='height: 3000px'></div>"_s };
    for (bool findOverlayInUIProcess : findOverlayInUIProcessValues()) {
        SCOPED_TRACE(findOverlayInUIProcess ? "find overlay in the UI process" : "find overlay in the web process");
        for (auto [variant, name] : variants) {
            // The web process overlay hides a moved find indicator only in FindController::drawRect which a short scroll does not trigger.
            if (!findOverlayInUIProcess && variant == Variant::ScrollByLessThanViewport)
                continue;
            SCOPED_TRACE(name);
            FindTestPage page { FindTestFixtures::singleFrame(body), GetParam(), findOverlayConfiguration(findOverlayInUIProcess) };
            TestWKWebView *webView { page.webView() };
            RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
            [webView _setFindDelegate:findDelegate.get()];

            [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
            if (findOverlayInUIProcess)
                ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
            else {
                EXPECT_TRUE(Util::waitFor([&] {
                    auto values { windowRedValues(webView, { mainDimPoint }) };
                    return values.size() == 1 && values[0] <= dimOverWhite + 2;
                }));
            }
            ASSERT_TRUE(Util::waitFor([&] {
                return !CGRectIsNull(installedTextIndicatorRect(webView));
            }));

            switch (variant) {
            case Variant::ScrollPastMatch:
                [webView objectByEvaluatingJavaScript:@"scrollTo(0, 560); true"];
                break;
            case Variant::ScrollByLessThanViewport:
                [webView objectByEvaluatingJavaScript:@"scrollTo(0, 100); true"];
                break;
            case Variant::WheelScroll:
                [webView wheelEventAtPoint:[webView convertPoint:CGPointMake(400, 300) toView:nil] wheelDelta:CGSizeMake(0, -560)];
                EXPECT_TRUE(Util::waitFor([&] {
                    return scrollY(webView, { }) >= 560;
                }));
                break;
            case Variant::InsertAboveMatch:
                [webView objectByEvaluatingJavaScript:@"match.before(Object.assign(document.createElement('div'), { style: 'height: 100px' })); true"];
                break;
            }
            [webView waitForNextPresentationUpdate];
            [webView objectByEvaluatingJavaScript:@"true"];
            EXPECT_TRUE(CGRectIsNull(installedTextIndicatorRect(webView)));
            if (findOverlayInUIProcess)
                EXPECT_TRUE(isShownWithoutFade(findOverlayOpacitySample(webView)));
        }
    }
}

TEST_P(FindOverlay, FindIndicatorStaysWhenMatchDoesNotMove)
{
    static constexpr auto style { "<style>body { margin: 0; font: 16px/20px monospace } p { margin: 0 }</style>"_s };
    auto rootWithMainFrameMatch { FindTestFixtures::singleFrame(makeString(style, "<div style='height: 200px'></div><p id='match'>hello</p><div style='height: 3000px'></div>"_s)) };
    auto rootWithChildFrameMatch { mainAndChildFrame("nothing"_s, "hello"_s) };
    rootWithChildFrameMatch.children[0].body = makeString(rootWithChildFrameMatch.children[0].body, "<div id='below' style='position: absolute; top: 200px'></div>"_s);
    for (bool findOverlayInUIProcess : findOverlayInUIProcessValues()) {
        SCOPED_TRACE(findOverlayInUIProcess ? "find overlay in the UI process" : "find overlay in the web process");
        for (bool matchIsInChildFrame : { false, true }) {
            SCOPED_TRACE(matchIsInChildFrame ? "match in the child frame" : "match in the main frame");
            FindTestPage page { matchIsInChildFrame ? rootWithChildFrameMatch : rootWithMainFrameMatch, GetParam(), findOverlayConfiguration(findOverlayInUIProcess) };
            TestWKWebView *webView { page.webView() };
            RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
            [webView _setFindDelegate:findDelegate.get()];
            RetainPtr frame { frameInfo(webView, matchIsInChildFrame ? Vector<unsigned> { 0 } : Vector<unsigned> { }) };

            [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
            ASSERT_TRUE(Util::waitFor([&] {
                return !CGRectIsNull(installedTextIndicatorRect(webView));
            }));
            CGRect indicatorRect { installedTextIndicatorRect(webView) };

            NSString *script { matchIsInChildFrame ? @"below.append(Object.assign(document.createElement('div'), { style: 'height: 100px' })); true" : @"match.after(Object.assign(document.createElement('div'), { style: 'height: 100px' })); true" };
            [webView objectByEvaluatingJavaScript:script inFrame:frame.get()];
            [webView waitForNextPresentationUpdate];
            [webView objectByCallingAsyncFunction:@"await new Promise(resolve => requestAnimationFrame(() => setTimeout(resolve)))" withArguments:nil inFrame:frame.get() inContentWorld:WKContentWorld.pageWorld];
            waitForRenderingUpdateInMainFrame(webView);
            [webView waitForNextPresentationUpdate];
            [webView objectByEvaluatingJavaScript:@"true" inFrame:frame.get()];
            EXPECT_TRUE(CGRectEqualToRect(installedTextIndicatorRect(webView), indicatorRect));
        }
    }
}

TEST_P(FindOverlay, FindIndicatorDoesNotLayOutWhileStylesheetsLoad)
{
    static constexpr auto body { "<style>body { margin: 0; font: 16px/20px monospace } p { margin: 0 }</style>"
        "<div style='height: 200px'></div><p id='match'>hello</p><div style='height: 3000px'></div>"_s };
    HTTPServer::ResponseMap resources;
    resources.add("/pending.css"_s, HTTPResponse { HTTPResponse::Behavior::NeverSendResponse });
    loadPage(FindTestFixtures::singleFrame(body), findOverlayConfiguration(), WTF::move(resources));

    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    ASSERT_TRUE(Util::waitFor([&] {
        return !CGRectIsNull(installedTextIndicatorRect(webView));
    }));
    CGRect indicatorRect { installedTextIndicatorRect(webView) };

    // While a stylesheet loads, the page does not lay out the content inserted above the match.
    [webView objectByEvaluatingJavaScript:@"document.head.append(Object.assign(document.createElement('link'), { rel: 'stylesheet', href: '/pending.css' }));"
        "match.before(Object.assign(document.createElement('div'), { style: 'height: 100px' })); true"];
    [webView waitForNextPresentationUpdate];
    [webView objectByEvaluatingJavaScript:@"true"];
    EXPECT_TRUE(CGRectEqualToRect(installedTextIndicatorRect(webView), indicatorRect));
    EXPECT_TRUE(isShownWithoutFade(findOverlayOpacitySample(webView)));
}

TEST_P(FindOverlay, FindIndicatorInChildFrameHidesAfterScroll)
{
    enum class Variant : bool { ChildFrameScroll, MainFrameScrollByLessThanViewport };
    static constexpr std::array variants {
        std::pair { Variant::ChildFrameScroll, "child frame scroll" },
        std::pair { Variant::MainFrameScrollByLessThanViewport, "main frame scroll by less than the viewport" },
    };
    auto root { mainAndChildFrame("nothing"_s, "hello"_s) };
    root.body = makeString(root.body, "<div style='height: 3000px'></div>"_s);
    root.children[0].body = makeString(root.children[0].body, "<div style='height: 1000px'></div>"_s);
    for (bool findOverlayInUIProcess : findOverlayInUIProcessValues()) {
        SCOPED_TRACE(findOverlayInUIProcess ? "find overlay in the UI process" : "find overlay in the web process");
        for (auto [variant, name] : variants) {
            if (!findOverlayInUIProcess && variant == Variant::MainFrameScrollByLessThanViewport)
                continue;
            SCOPED_TRACE(name);
            FindTestPage page { root, GetParam(), findOverlayConfiguration(findOverlayInUIProcess, WithInternals::Yes) };
            TestWKWebView *webView { page.webView() };
            RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
            [webView _setFindDelegate:findDelegate.get()];
            RetainPtr childFrame { frameInfo(webView, { 0 }) };

            [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
            ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
            if (findOverlayInUIProcess)
                ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
            ASSERT_TRUE(Util::waitFor([&] {
                return !CGRectIsNull(installedTextIndicatorRect(webView));
            }));

            switch (variant) {
            case Variant::ChildFrameScroll:
                [webView objectByEvaluatingJavaScript:@"scrollTo(0, 10); true" inFrame:childFrame.get()];
                break;
            case Variant::MainFrameScrollByLessThanViewport: {
                [webView objectByEvaluatingJavaScript:@"scrollTo(0, 50); true"];
                // Wait for the scroll to reach the child frame's process without making that process render.
                waitForRenderingUpdateInMainFrame(webView);
                bool childFrameWillRender { static_cast<bool>([[webView objectByEvaluatingJavaScript:@"internals.timeToNextRenderingUpdate() !== null" inFrame:childFrame.get()] boolValue]) };
                EXPECT_TRUE(childFrameWillRender || CGRectIsNull(installedTextIndicatorRect(webView)));
                break;
            }
            }
            [webView waitForNextPresentationUpdate];
            [webView objectByEvaluatingJavaScript:@"true" inFrame:childFrame.get()];
            EXPECT_TRUE(CGRectIsNull(installedTextIndicatorRect(webView)));
            if (findOverlayInUIProcess)
                EXPECT_TRUE(isShownWithoutFade(findOverlayOpacitySample(webView)));
        }
    }
}

TEST_P(FindOverlay, DismissalHidesFindIndicatorShownWithOverlay)
{
    enum class Variant : bool { HideFindUI, MainFrameProvisionalLoad };
    static constexpr std::array variants {
        std::pair { Variant::HideFindUI, "hide find UI" },
        std::pair { Variant::MainFrameProvisionalLoad, "main frame provisional load" },
    };
    for (auto [variant, name] : variants) {
        SCOPED_TRACE(name);
        auto nextPage { makeString(matchStyle, "<p style='left: 20px; top: 20px'>next</p>"_s) };
        FindTestPage page { mainAndChildFrame("nothing"_s, "hello"_s), GetParam(), findOverlayConfiguration(true, WithInternals::Yes), htmlResources({ { "/next"_s, nextPage } }) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        RetainPtr childFrame { frameInfo(webView, { 0 }) };
        bool childFrameHasOwnProcess { hasOwnProcess(webView, { 0 }) };
        if (GetParam() == SiteIsolation::On)
            ASSERT_TRUE(childFrameHasOwnProcess);
        RetainPtr navigationDelegate { navigationDelegateAllowingAnyCertificate(webView) };
        BlockPtr<void(WKNavigationResponsePolicy)> decideResponsePolicy;
        [navigationDelegate setDecidePolicyForNavigationResponse:makeBlockPtr([&](WKNavigationResponse *response, void (^decisionHandler)(WKNavigationResponsePolicy)) {
            if (response.forMainFrame)
                decideResponsePolicy = makeBlockPtr(decisionHandler);
            else
                decisionHandler(WKNavigationResponsePolicyAllow);
        }).get()];

        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
        ASSERT_FALSE(CGRectIsNull(installedTextIndicatorRect(webView)));

        {
            std::optional<StoppedProcess> stoppedChildFrame;
            if (childFrameHasOwnProcess && variant != Variant::MainFrameProvisionalLoad)
                stoppedChildFrame.emplace(processIdentifier(webView, { 0 }));

            switch (variant) {
            case Variant::HideFindUI:
                [webView _hideFindUI];
                break;
            case Variant::MainFrameProvisionalLoad:
                [webView evaluateJavaScript:@"location.href = '/next'" completionHandler:nil];
                ASSERT_TRUE(Util::waitFor([&] {
                    return !!decideResponsePolicy;
                }));
                break;
            }

            if (variant == Variant::MainFrameProvisionalLoad)
                EXPECT_TRUE(isShownWithoutFade(findOverlayOpacitySample(webView)));
            else {
                ASSERT_TRUE(Util::waitFor([&] {
                    return hasStartedFadingOut(findOverlayOpacitySample(webView));
                }));
            }
            [webView objectByEvaluatingJavaScript:@"true"];
            EXPECT_TRUE(CGRectIsNull(installedTextIndicatorRect(webView)));
        }

        [webView objectByEvaluatingJavaScript:@"true" inFrame:childFrame.get()];
        EXPECT_TRUE(CGRectIsNull(installedTextIndicatorRect(webView)));
        if (variant == Variant::MainFrameProvisionalLoad) {
            bool didFailProvisionalNavigation { false };
            [navigationDelegate setDidFailProvisionalNavigation:makeBlockPtr([&](WKWebView *, WKNavigation *, NSError *) {
                didFailProvisionalNavigation = true;
            }).get()];
            decideResponsePolicy(WKNavigationResponsePolicyCancel);
            Util::run(&didFailProvisionalNavigation);
        }
        EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
    }
}

TEST_P(FindOverlay, HideFindUILeavesTemporaryIndicatorToItsProcess)
{
    loadPage(mainAndChildFrame("hello"_s, "nothing"_s), findOverlayConfiguration());

    // Without the find overlay, the find indicator is temporary and fades on a timer.
    [webView _setTextIndicatorFadeSuspendedForTesting:YES];
    [webView _findString:@"hello" options:findOptionsWithoutOverlay maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(Util::waitFor([&] {
        return !CGRectIsNull(installedTextIndicatorRect(webView));
    }));

    {
        StoppedProcess stoppedMainFrame { processIdentifier(webView, { }) };
        [webView _hideFindUI];
        EXPECT_FALSE(CGRectIsNull(installedTextIndicatorRect(webView)));
    }
    EXPECT_TRUE(Util::waitFor([&] {
        return CGRectIsNull(installedTextIndicatorRect(webView));
    }));
}

TEST_P(FindOverlay, HideFindUILeavesLookUpIndicatorToWebProcess)
{
    HTTPServer server { {
        { "/"_s, { "<div style='font-size: 32px'>Foobar</div><p>hello</p><iframe src='https://b.com/child'></iframe>"_s } },
        { "/child"_s, { "<p>hello</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy };
    RetainPtr configuration { findOverlayConfiguration() };
    [configuration setWebsiteDataStore:server.httpsProxyConfiguration().websiteDataStore];
    RetainPtr webView { adoptNS([[WKWebViewForTestingImmediateActions alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]) };
    [webView _setWindowOcclusionDetectionEnabled:NO];
    [[webView window] orderFrontRegardless];
    RetainPtr navigationDelegate { navigationDelegateAllowingAnyCertificate(webView.get()) };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr findDelegate { adoptNS([FindOverlayFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView.get()));
    ASSERT_TRUE(Util::waitFor([&] {
        return !CGRectIsNull(installedTextIndicatorRect(webView.get()));
    }));
    CGRect findIndicatorRect { installedTextIndicatorRect(webView.get()) };

    // The find's selection would limit Look Up to the paragraph of the match.
    [webView objectByEvaluatingJavaScript:@"getSelection().removeAllRanges(); true"];

    auto [hitTestResult, actionType] = [webView simulateImmediateAction:NSMakePoint(16, 16)];
    ASSERT_EQ(actionType, _WKImmediateActionLookupText);
    CGRect lookUpIndicatorRect { installedTextIndicatorRect(webView.get()) };
    ASSERT_FALSE(CGRectIsNull(lookUpIndicatorRect));
    EXPECT_FALSE(CGRectEqualToRect(lookUpIndicatorRect, findIndicatorRect));

    pid_t mainFrameProcessIdentifier { processIdentifier(webView.get(), { }) };
    pid_t childFrameProcessIdentifier { processIdentifier(webView.get(), { 0 }) };
    RetainPtr childFrame { frameInfo(webView.get(), { 0 }) };
    {
        StoppedProcess stoppedMainFrame { mainFrameProcessIdentifier };
        std::optional<StoppedProcess> stoppedChildFrame;
        if (childFrameProcessIdentifier != mainFrameProcessIdentifier)
            stoppedChildFrame.emplace(childFrameProcessIdentifier);
        [webView _hideFindUI];
        Vector<OpacitySample> samples;
        EXPECT_TRUE(sampleFindOverlayOpacityUntil(webView.get(), samples, hasFadedOut));
        EXPECT_TRUE(CGRectEqualToRect(installedTextIndicatorRect(webView.get()), lookUpIndicatorRect));
    }
    [webView objectByEvaluatingJavaScript:@"true" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return CGRectIsNull(installedTextIndicatorRect(webView.get()));
    }));
}

} // namespace TestWebKitAPI

#endif // PLATFORM(MAC)
