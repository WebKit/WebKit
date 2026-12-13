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

#if PLATFORM(IOS_FAMILY)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/CGImagePixelReader.h"
#import "Helpers/cocoa/FindInPageUtilities.h"
#import "Helpers/cocoa/FindInteractionTester.h"
#import "Helpers/cocoa/FindStateSnapshot.h"
#import "Helpers/cocoa/FindTestFixtures.h"
#import "Helpers/cocoa/PDFTestHelpers.h"
#import "Helpers/cocoa/PrivateFindSPITester.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import "Helpers/ios/IOSMouseEventTestHarness.h"
#import "InstanceMethodSwizzler.h"
#import "UIKitSPIForTesting.h"
#import <WebCore/Color.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKNavigationResponse.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <objc/runtime.h>
#import <signal.h>
#import <wtf/BlockPtr.h>
#import <wtf/MonotonicTime.h>
#import <wtf/Scope.h>
#import <wtf/text/StringBuilder.h>

@interface WKWebView (FindInteractionZoomAndResize)
- (UIView *)viewForZoomingInScrollView:(UIScrollView *)scrollView;
- (void)scrollViewDidEndZooming:(UIScrollView *)scrollView withView:(UIView *)view atScale:(CGFloat)scale;
#if HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)
- (void)_beginLiveResize;
- (void)_endLiveResize:(BOOL)didForceEndLiveResize;
#endif
@end

@interface UIScrollView (FindInteractionZoomAnimation)
@property (nonatomic, readonly) BOOL _wk_isZoomAnimating;
@end

#if HAVE(UIFINDINTERACTION)
@interface WKWebView () <UITextSearching>
- (void)didBeginTextSearchOperation;
@end
#endif

namespace TestWebKitAPI {

using FindTestFixtures::childDimPoint;
using FindTestFixtures::mainDimPoint;

class FindInteraction : public ::testing::TestWithParam<SiteIsolation> {
protected:
    enum class Expected : bool { Dim, White };
    struct PixelSample {
        ASCIILiteral description;
        CGPoint point;
        Expected expected;
    };

    // SRGBA(26, 26, 26, 64), the find overlay color, over white.
    static constexpr int dimOverWhite { 198 };

#if HAVE(UIFINDINTERACTION)
    // CA draws model values, so the fade in does not change the result.
    static RetainPtr<CGImageRef> findOverlayImage(TestWKWebView *webView, CGRect rectInOverlay)
    {
        RetainPtr overlayLayer { [webView _layerForFindOverlay] };
        if (!overlayLayer || [overlayLayer opacity] != 1)
            return nullptr;

        CGFloat scale { [[webView traitCollection] displayScale] };
        size_t width { static_cast<size_t>(std::lround(CGRectGetWidth(rectInOverlay) * scale)) };
        size_t height { static_cast<size_t>(std::lround(CGRectGetHeight(rectInOverlay) * scale)) };
        RetainPtr colorSpace { adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceSRGB)) };
        RetainPtr context { adoptCF(CGBitmapContextCreate(nullptr, width, height, 8, 4 * width, colorSpace, static_cast<uint32_t>(kCGImageAlphaPremultipliedLast) | static_cast<uint32_t>(kCGBitmapByteOrder32Big))) };
        CGContextSetRGBFillColor(context, 1, 1, 1, 1);
        CGContextFillRect(context, CGRectMake(0, 0, width, height));
        CGContextTranslateCTM(context, 0, height);
        CGContextScaleCTM(context, scale, -scale);
        CGContextTranslateCTM(context, -CGRectGetMinX(rectInOverlay), -CGRectGetMinY(rectInOverlay));
        [overlayLayer renderInContext:context];
        return adoptCF(CGBitmapContextCreateImage(context));
    }

    static Vector<WebCore::SRGBA<uint8_t>> findOverlayColors(TestWKWebView *webView, const Vector<CGPoint>& pointsInOverlay)
    {
        CGRect rectInOverlay { CGRectNull };
        for (auto point : pointsInOverlay)
            rectInOverlay = CGRectUnion(rectInOverlay, CGRectMake(point.x, point.y, 1, 1));
        rectInOverlay = CGRectIntegral(CGRectInset(rectInOverlay, -1, -1));
        RetainPtr image { findOverlayImage(webView, rectInOverlay) };
        if (!image)
            return { };

        CGImagePixelReader reader { image };
        long scale { std::lround([[webView traitCollection] displayScale]) };
        return WTF::map(pointsInOverlay, [&](CGPoint point) {
            long left { std::lround((point.x - CGRectGetMinX(rectInOverlay)) * scale) };
            long top { std::lround((point.y - CGRectGetMinY(rectInOverlay)) * scale) };
            std::array<long, 4> sums { };
            for (long y = top; y < top + scale; ++y) {
                for (long x = left; x < left + scale; ++x) {
                    auto color { reader.at(static_cast<unsigned>(x), static_cast<unsigned>(y)).toColorTypeLossy<WebCore::SRGBA<uint8_t>>().resolved() };
                    sums[0] += color.red;
                    sums[1] += color.green;
                    sums[2] += color.blue;
                    sums[3] += color.alpha;
                }
            }
            auto average { [scale](long sum) {
                return static_cast<uint8_t>(std::lround(static_cast<double>(sum) / (scale * scale)));
            } };
            return WebCore::SRGBA<uint8_t> { average(sums[0]), average(sums[1]), average(sums[2]), average(sums[3]) };
        });
    }

    // The most frequent color leaves out the text drawn over a highlighted match.
    static std::optional<WebCore::SRGBA<uint8_t>> mostFrequentFindOverlayColor(TestWKWebView *webView, CGRect rectInOverlay)
    {
        RetainPtr image { findOverlayImage(webView, rectInOverlay) };
        if (!image)
            return std::nullopt;

        CGImagePixelReader reader { image };
        Vector<uint32_t> packedColors;
        for (unsigned y = 0; y < reader.height(); ++y) {
            for (unsigned x = 0; x < reader.width(); ++x) {
                auto color { reader.at(x, y).toColorTypeLossy<WebCore::SRGBA<uint8_t>>().resolved() };
                packedColors.append(static_cast<uint32_t>(color.red) << 24 | static_cast<uint32_t>(color.green) << 16 | static_cast<uint32_t>(color.blue) << 8 | color.alpha);
            }
        }
        if (packedColors.isEmpty())
            return std::nullopt;

        std::ranges::sort(packedColors);
        uint32_t mostFrequent { packedColors[0] };
        size_t longestRun { 0 };
        for (size_t start = 0; start < packedColors.size();) {
            size_t end { start };
            while (end < packedColors.size() && packedColors[end] == packedColors[start])
                ++end;
            if (end - start > longestRun) {
                longestRun = end - start;
                mostFrequent = packedColors[start];
            }
            start = end;
        }
        return WebCore::SRGBA<uint8_t> { static_cast<uint8_t>(mostFrequent >> 24), static_cast<uint8_t>(mostFrequent >> 16), static_cast<uint8_t>(mostFrequent >> 8), static_cast<uint8_t>(mostFrequent) };
    }
#endif

    static constexpr auto highlightColor { WebCore::SRGBA<uint8_t> { 255, 228, 56 } };

    static bool isHighlightColor(std::optional<WebCore::SRGBA<uint8_t>> color)
    {
        return color && color->resolved().red >= 253 && std::abs(color->resolved().green - highlightColor.resolved().green) <= 3 && std::abs(color->resolved().blue - highlightColor.resolved().blue) <= 3;
    }

#if HAVE(UIFINDINTERACTION)
    static RetainPtr<UITextSearchOptions> searchOptions(UITextSearchMatchMethod method, NSStringCompareOptions compareOptions = NSCaseInsensitiveSearch)
    {
        RetainPtr options = adoptNS([UITextSearchOptions new]);
        [options setWordMatchMethod:method];
        [options setStringCompareOptions:compareOptions];
        return options;
    }
#endif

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

    static int pageOverlayCountInProcessOfFrame(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        return [[webView objectByEvaluatingJavaScript:@"internals.pageOverlayCount()" inFrame:frameInfo(webView, path)] intValue];
    }

    static void navigateMainFrame(TestWKWebView *webView, NSString *url)
    {
        [webView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", url] completionHandler:nil];
        [webView _test_waitForDidFinishNavigationWhileIgnoringSSLErrors];
    }
};

#if HAVE(UIFINDINTERACTION)
INSTANTIATE_TEST_SUITE_P(FindInPage, FindInteraction, testing::Values(SiteIsolation::Off, SiteIsolation::On), [](auto& info) {
    return std::string { info.param == SiteIsolation::On ? "SiteIsolation" : "NoSiteIsolation" };
});

TEST_P(FindInteraction, PerformTextSearch)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello hello hello</p>"_s), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 3u);
    EXPECT_EQ([find.performTextSearch(@"goodbye") count], 0u);
}

TEST_P(FindInteraction, CaseSensitivity)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>Hello hello</p>"_s), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello", searchOptions(UITextSearchMatchMethodContains).get()) count], 2u);
    EXPECT_EQ([find.performTextSearch(@"hello", searchOptions(UITextSearchMatchMethodContains, 0).get()) count], 1u);
}

TEST_P(FindInteraction, WordMatchMethods)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello othello helloworld</p>"_s), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello", searchOptions(UITextSearchMatchMethodContains).get()) count], 3u);
    EXPECT_EQ([find.performTextSearch(@"hello", searchOptions(UITextSearchMatchMethodStartsWith).get()) count], 2u);
    EXPECT_EQ([find.performTextSearch(@"hello", searchOptions(UITextSearchMatchMethodFullWord).get()) count], 1u);
}

TEST_P(FindInteraction, DecorateShowsOverlay)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello</p>"_s), GetParam() };
    FindInteractionTester find { page.webView() };

    find.didBeginTextSearchOperation();
    auto ranges = find.performTextSearch(@"hello");
    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);
    EXPECT_TRUE(FindStateSnapshot::capture(page.webView()).hasFindOverlayLayer);

    find.didEndTextSearchOperation();
    EXPECT_FALSE(FindStateSnapshot::capture(page.webView()).hasFindOverlayLayer);
}

TEST_P(FindInteraction, SingleFrameDimsPageAndRingsMatches)
{
    RetainPtr configuration { adoptNS([WKWebViewConfiguration new]) };
    setFindOverlayInUIProcessEnabled(configuration, false);
    // More than 20 matches make drawRect() shrink wrap only the rects near the dirty rect. The cluster crosses a tile edge, and
    // #endsAtTileEdge ends at one.
    FindTestPage page { FindTestFixtures::singleFrame("<meta name='viewport' content='width=device-width, initial-scale=1'>"
        "<style>"
        "body { margin: 0; height: 3000px; background: white; }"
        "p { position: absolute; margin: 0; font: 20px/25px Courier; }"
        "</style>"
        "<p style='left: 40px; top: 40px'>hello</p>"
        "<p style='left: 40px; top: 200px'>hello</p>"
        "<p id='cluster' style='left: 200px; top: 300px; line-height: 21px'>hellohellohellohellohellohello<br>hello<br>hellohello</p>"
        "<p id='endsAtTileEdge' style='left: 600px; top: 488px'>hello</p>"
        "<p style='left: 40px; top: 2000px; width: 720px'>hello hello hello hello hello hello hello hello hello hello hello hello "
        "hello hello hello hello hello hello hello hello hello hello hello hello</p>"_s), GetParam(), configuration };
    RetainPtr webView { page.webView() };
    FindInteractionTester find { webView };

    static constexpr CGRect clusterFirstLine { { 200, 299 }, { 360, 23 } };
    RetainPtr<NSArray<NSNumber *>> clusterFirstLineEdges { [webView objectByEvaluatingJavaScript:@"(() => {"
        "const range = document.createRange();"
        "range.selectNodeContents(cluster.firstChild);"
        "const rect = range.getBoundingClientRect();"
        "return [rect.left, rect.top, rect.right, rect.bottom];"
        "})()"] };
    ASSERT_EQ([clusterFirstLineEdges count], 4u);
    EXPECT_NEAR([clusterFirstLineEdges[0] doubleValue], CGRectGetMinX(clusterFirstLine), 0.5) << "the samples assume that a CSS pixel is a point";
    EXPECT_NEAR([clusterFirstLineEdges[1] doubleValue], CGRectGetMinY(clusterFirstLine), 0.5) << "the samples assume that a CSS pixel is a point";
    EXPECT_NEAR([clusterFirstLineEdges[2] doubleValue], CGRectGetMaxX(clusterFirstLine), 0.5) << "the samples assume Courier's advance of 12 pixels at 20 pixels";
    EXPECT_NEAR([clusterFirstLineEdges[3] doubleValue], CGRectGetMaxY(clusterFirstLine), 0.5) << "the samples assume that Courier's text is 23 pixels high at 20 pixels";
    static constexpr CGRect matchEndingAtTileEdge { { 600, 489 }, { 60, 23 } };
    RetainPtr<NSNumber> matchEndingAtTileEdgeBottom { [webView objectByEvaluatingJavaScript:@"(() => {"
        "const range = document.createRange();"
        "range.selectNodeContents(endsAtTileEdge);"
        "return range.getBoundingClientRect().bottom;"
        "})()"] };
    EXPECT_EQ([matchEndingAtTileEdgeBottom doubleValue], CGRectGetMaxY(matchEndingAtTileEdge)) << "the sample below the match in #endsAtTileEdge assumes that the match ends at the edge between two tiles";
    CGFloat scale { [[webView traitCollection] displayScale] };
    ASSERT_EQ(scale, std::round(scale)) << "the samples average whole device pixels";

    static constexpr std::array samples {
        PixelSample { "dim over white"_s, { 600, 100 }, Expected::Dim },
        PixelSample { "hole"_s, { 60, 205 }, Expected::White },
        PixelSample { "ring left of where the first and second lines of the cluster overlap"_s, { 199, 322 }, Expected::White },
        PixelSample { "ring left of where the second and third lines of the cluster overlap"_s, { 199, 343 }, Expected::White },
        PixelSample { "ring below a match that ends at the edge between two tiles"_s, { 630, 512 }, Expected::White },
    };
    static constexpr CGFloat clusterTopRingY { clusterFirstLine.origin.y - 1 };
    static constexpr CGRect highlightedMatchInterior { { 43, 44 }, { 54, 17 } };

    find.didBeginTextSearchOperation();
    auto ranges { find.performTextSearch(@"hello") };
    EXPECT_EQ([ranges count], 36u);
    for (UITextRange *range in ranges.get())
        find.decorateFoundTextRange(range, UITextSearchFoundTextStyleFound);
    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);

    static constexpr CGPoint clusterFirstLineCenter { 380, 310 };
    static constexpr CGPoint dimBelowMatchEndingAtTileEdge { 630, 530 };
    Vector<CGPoint> dimAndHoleCenters { samples[0].point, samples[1].point, clusterFirstLineCenter, dimBelowMatchEndingAtTileEdge };
    EXPECT_TRUE(Util::waitFor([&] {
        auto colors { findOverlayColors(webView, dimAndHoleCenters) };
        return colors.size() == dimAndHoleCenters.size()
            && std::abs(colors[0].resolved().red - dimOverWhite) <= 2
            && colors[1].resolved().red >= 253
            && colors[2].resolved().red >= 253
            && std::abs(colors[3].resolved().red - dimOverWhite) <= 2
            && isHighlightColor(mostFrequentFindOverlayColor(webView, highlightedMatchInterior));
    }));

    // The tile below #endsAtTileEdge draws the bottom ring only because findOverlayMatchSearchRect() inflates the dirty rect.
    RetainPtr overlayLayer { [webView _layerForFindOverlay] };
    ASSERT_TRUE(overlayLayer);
    Vector<CGFloat> tileEdgesInClusterTopRing;
    bool hasTileBelowMatchEndingAtTileEdge { false };
    Vector<RetainPtr<CALayer>> layers { overlayLayer };
    while (!layers.isEmpty()) {
        RetainPtr layer { layers.takeLast() };
        for (CALayer *sublayer in [layer sublayers])
            layers.append(sublayer);
        if (![layer contents])
            continue;
        CGRect tileRect { [layer convertRect:[layer bounds] toLayer:overlayLayer] };
        CGFloat edge { CGRectGetMinX(tileRect) };
        if (edge > CGRectGetMinX(clusterFirstLine) + 3 && edge < CGRectGetMaxX(clusterFirstLine) - 3 && CGRectGetMinY(tileRect) <= clusterTopRingY && CGRectGetMaxY(tileRect) > clusterTopRingY && !tileEdgesInClusterTopRing.contains(edge))
            tileEdgesInClusterTopRing.append(edge);
        if (CGRectGetMinY(tileRect) == CGRectGetMaxY(matchEndingAtTileEdge) && CGRectGetMinX(tileRect) <= CGRectGetMidX(matchEndingAtTileEdge) && CGRectGetMaxX(tileRect) > CGRectGetMidX(matchEndingAtTileEdge))
            hasTileBelowMatchEndingAtTileEdge = true;
    }
    ASSERT_FALSE(tileEdgesInClusterTopRing.isEmpty()) << "no edge between tiles crosses the cluster's top ring";
    ASSERT_TRUE(hasTileBelowMatchEndingAtTileEdge) << "no tile starts where the match in #endsAtTileEdge ends";

    auto points { WTF::map(samples, [](auto& sample) {
        return sample.point;
    }) };
    for (auto edge : tileEdgesInClusterTopRing)
        points.appendList({ CGPoint { edge - 1, clusterTopRingY }, CGPoint { edge, clusterTopRingY } });

    auto colors { findOverlayColors(webView, points) };
    ASSERT_EQ(colors.size(), points.size());
    for (size_t i = 0; i < samples.size(); ++i) {
        auto& sample { samples[i] };
        int red { colors[i].resolved().red };
        switch (sample.expected) {
        case Expected::Dim:
            EXPECT_NEAR(red, dimOverWhite, 2) << sample.description.characters() << " at (" << sample.point.x << ", " << sample.point.y << ")";
            break;
        case Expected::White:
            EXPECT_GE(red, 253) << sample.description.characters() << " at (" << sample.point.x << ", " << sample.point.y << ")";
            break;
        }
    }
    for (size_t i = samples.size(); i < points.size(); ++i)
        EXPECT_GE(int { colors[i].resolved().red }, 253) << "cluster's top ring next to the edge between two tiles at (" << points[i].x << ", " << points[i].y << ")";

    auto highlightedMatchColor { mostFrequentFindOverlayColor(webView, highlightedMatchInterior) };
    ASSERT_TRUE(highlightedMatchColor);
    EXPECT_GE(int { highlightedMatchColor->resolved().red }, 253);
    EXPECT_NEAR(highlightedMatchColor->resolved().green, highlightColor.resolved().green, 3);
    EXPECT_NEAR(highlightedMatchColor->resolved().blue, highlightColor.resolved().blue, 3);

    find.didEndTextSearchOperation();
}

TEST_P(FindInteraction, WebProcessOverlayDrawsHighlightedMatch)
{
    RetainPtr configuration { adoptNS([WKWebViewConfiguration new]) };
    setFindOverlayInUIProcessEnabled(configuration, false);
    FindTestPage page { FindTestFixtures::singleFrame(FindTestFixtures::wrappedMatchPage()), GetParam(), configuration };
    RetainPtr webView { page.webView() };
    FindInteractionTester find { webView };

    static constexpr std::array highlightedMatchLines { CGRect { { 40, 41 }, { 96, 23 } }, CGRect { { 40, 66 }, { 48, 23 } } };
    RetainPtr<NSArray<NSArray<NSNumber *> *>> lineRects { [webView objectByEvaluatingJavaScript:@"(() => {"
        "const range = document.createRange();"
        "range.selectNodeContents(document.querySelector('p').firstChild);"
        "return [...range.getClientRects()].map(rect => [rect.left, rect.top, rect.right, rect.bottom]);"
        "})()"] };
    ASSERT_EQ([lineRects count], highlightedMatchLines.size()) << "the samples assume that the highlighted match wraps to two lines";
    for (size_t i = 0; i < highlightedMatchLines.size(); ++i) {
        auto& line { highlightedMatchLines[i] };
        EXPECT_NEAR([lineRects[i][0] doubleValue], CGRectGetMinX(line), 0.5) << "line " << i;
        EXPECT_NEAR([lineRects[i][1] doubleValue], CGRectGetMinY(line), 0.5) << "line " << i;
        EXPECT_NEAR([lineRects[i][2] doubleValue], CGRectGetMaxX(line), 0.5) << "line " << i << ": the samples assume Courier's advance of 12 pixels at 20 pixels";
        EXPECT_NEAR([lineRects[i][3] doubleValue], CGRectGetMaxY(line), 0.5) << "line " << i << ": the samples assume that Courier's text is 23 pixels high at 20 pixels";
    }
    CGFloat scale { [[webView traitCollection] displayScale] };
    ASSERT_EQ(scale, std::round(scale)) << "the samples average whole device pixels";

    struct HighlightSample {
        ASCIILiteral description;
        CGPoint point;
        bool isHighlighted;
    };
    static constexpr std::array samples {
        HighlightSample { "in TextIndicator's margin right of the first line's text"_s, { 136, 50 }, true },
        HighlightSample { "between the two lines"_s, { 60, 65 }, true },
        HighlightSample { "top left corner of the highlight's bounding rect"_s, { 39, 40 }, false },
        HighlightSample { "right of the second line and below the first line"_s, { 110, 78 }, false },
        HighlightSample { "match that is not the highlighted match"_s, { 100, 212 }, false },
    };

    find.didBeginTextSearchOperation();
    auto ranges { find.performTextSearch(@"matching text") };
    ASSERT_EQ([ranges count], 2u);
    for (UITextRange *range in ranges.get())
        find.decorateFoundTextRange(range, UITextSearchFoundTextStyleFound);
    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);

    EXPECT_TRUE(Util::waitFor([&] {
        return isHighlightColor(mostFrequentFindOverlayColor(webView, highlightedMatchLines[0]));
    }));

    auto colors { findOverlayColors(webView, WTF::map(samples, [](auto& sample) {
        return sample.point;
    })) };
    ASSERT_EQ(colors.size(), samples.size());
    for (size_t i = 0; i < samples.size(); ++i) {
        auto color { colors[i].resolved() };
        EXPECT_EQ(isHighlightColor(colors[i]), samples[i].isHighlighted) << samples[i].description.characters() << " at (" << samples[i].point.x << ", " << samples[i].point.y << ") is " << int { color.red } << ", " << int { color.green } << ", " << int { color.blue };
    }

    auto darkestRedInFindOverlay { [webView](CGRect rect) {
        RetainPtr image { findOverlayImage(webView, rect) };
        EXPECT_TRUE(image);
        int darkestRed { 255 };
        if (!image)
            return darkestRed;
        CGImagePixelReader reader { image };
        for (unsigned y = 0; y < reader.height(); ++y) {
            for (unsigned x = 0; x < reader.width(); ++x)
                darkestRed = std::min<int>(darkestRed, reader.at(x, y).toColorTypeLossy<WebCore::SRGBA<uint8_t>>().resolved().red);
        }
        return darkestRed;
    } };
    static constexpr CGRect leftOfFirstLineHighlight { { 28, 41 }, { 11, 23 } };
    static constexpr CGRect rightOfFirstLineHighlight { { 137, 41 }, { 11, 23 } };
    EXPECT_LT(darkestRedInFindOverlay(highlightedMatchLines[0]), 100) << "the first line shows no text of TextIndicator's image";
    EXPECT_GE(darkestRedInFindOverlay(leftOfFirstLineHighlight), 100) << "TextIndicator's text shows left of the first line's highlight";
    EXPECT_GE(darkestRedInFindOverlay(rightOfFirstLineHighlight), 100) << "TextIndicator's text shows right of the first line's highlight";

    find.didEndTextSearchOperation();
}

TEST_P(FindInteraction, HighlightedDecorationWithoutFindSessionSelectsMatch)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello</p>"_s), GetParam() };
    FindInteractionTester find { page.webView() };

    auto ranges = find.performTextSearch(@"hello");
    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleFound);
    auto mainFrameWhenFound = FindStateSnapshot::capture(page.webView()).frame({ });
    ASSERT_TRUE(mainFrameWhenFound);
    EXPECT_WK_STREQ("", mainFrameWhenFound->selectedText);

    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);
    auto mainFrameWhenHighlighted = FindStateSnapshot::capture(page.webView()).frame({ });
    ASSERT_TRUE(mainFrameWhenHighlighted);
    EXPECT_WK_STREQ("hello", mainFrameWhenHighlighted->selectedText);
}

TEST_P(FindInteraction, HighlightedDecorationDuringFindSessionDoesNotChangeSelection)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello</p>"_s), GetParam() };
    FindInteractionTester find { page.webView() };

    find.didBeginTextSearchOperation();
    auto ranges = find.performTextSearch(@"hello");
    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);
    auto mainFrame = FindStateSnapshot::capture(page.webView()).frame({ });
    ASSERT_TRUE(mainFrame);
    EXPECT_WK_STREQ("", mainFrame->selectedText);
}

TEST_P(FindInteraction, FindSessionEndLeavesNoFindOverlayInAnyProcess)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithInternals() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    FindInteractionTester find { webView };

    int mainFrameProcessOverlayCountBefore { pageOverlayCountInProcessOfFrame(webView, { }) };
    int childFrameProcessOverlayCountBefore { pageOverlayCountInProcessOfFrame(webView, { 0 }) };

    find.didBeginTextSearchOperation();
    auto ranges { find.performTextSearch(@"hello") };
    ASSERT_EQ([ranges count], 2u);
    find.decorateFoundTextRange([ranges lastObject], UITextSearchFoundTextStyleFound);
    find.decorateFoundTextRange([ranges lastObject], UITextSearchFoundTextStyleHighlighted);
    EXPECT_EQ(pageOverlayCountInProcessOfFrame(webView, { }) - mainFrameProcessOverlayCountBefore, 1);
    EXPECT_EQ(pageOverlayCountInProcessOfFrame(webView, { 0 }) - childFrameProcessOverlayCountBefore, hasOwnProcess(webView, { 0 }) ? 0 : 1);

    find.didEndTextSearchOperation();
    ASSERT_NULL([webView _layerForFindOverlay]);

    EXPECT_EQ(pageOverlayCountInProcessOfFrame(webView, { }) - mainFrameProcessOverlayCountBefore, 0);
    EXPECT_EQ(pageOverlayCountInProcessOfFrame(webView, { 0 }) - childFrameProcessOverlayCountBefore, 0);
}

TEST_P(FindInteraction, HighlightedDecorationInFrameLoadedDuringFindSessionDoesNotChangeSelection)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>nothing</p>"_s), GetParam(), nil, htmlResources({ { "/late"_s, "<p>hello</p>"_s } }) };
    RetainPtr webView { page.webView() };
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    [webView objectByEvaluatingJavaScript:@"document.body.insertAdjacentHTML('beforeend', \"<iframe src='https://c.com/late'></iframe>\")"];
    ASSERT_TRUE(Util::waitFor([&] {
        RetainPtr childFrames { [[webView mainFrame] childFrames] };
        return [childFrames count] && [[webView objectByEvaluatingJavaScript:@"document.body?.textContent ?? ''" inFrame:[[childFrames firstObject] info]] isEqualToString:@"hello"];
    }));
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);

    auto ranges { find.performTextSearch(@"hello") };
    ASSERT_EQ([ranges count], 1u);
    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);
    auto childFrame { FindStateSnapshot::capture(webView).frame({ 0 }) };
    ASSERT_TRUE(childFrame);
    EXPECT_WK_STREQ("", childFrame->selectedText);
}

TEST_P(FindInteraction, HighlightedDecorationInCrossSiteFrameAfterFindSessionSelectsMatch)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    auto ranges { find.performTextSearch(@"hello") };
    ASSERT_EQ([ranges count], 2u);
    find.decorateFoundTextRange([ranges lastObject], UITextSearchFoundTextStyleHighlighted);
    auto childFrameDuringFindSession { FindStateSnapshot::capture(webView).frame({ 0 }) };
    ASSERT_TRUE(childFrameDuringFindSession);
    EXPECT_WK_STREQ("", childFrameDuringFindSession->selectedText);

    find.didEndTextSearchOperation();
    find.decorateFoundTextRange([ranges lastObject], UITextSearchFoundTextStyleFound);
    find.decorateFoundTextRange([ranges lastObject], UITextSearchFoundTextStyleHighlighted);
    auto childFrameAfterFindSession { FindStateSnapshot::capture(webView).frame({ 0 }) };
    ASSERT_TRUE(childFrameAfterFindSession);
    EXPECT_WK_STREQ("hello", childFrameAfterFindSession->selectedText);
}

TEST_P(FindInteraction, HighlightedDecorationAfterAddLayerForFindOverlayDoesNotChangeSelection)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello</p>"_s), GetParam() };
    RetainPtr webView { page.webView() };
    FindInteractionTester find { webView };

    [webView _addLayerForFindOverlay];
    ASSERT_TRUE(Util::waitFor([&] {
        return !![webView _layerForFindOverlay];
    }));

    auto ranges { find.performTextSearch(@"hello") };
    ASSERT_EQ([ranges count], 1u);
    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);
    auto mainFrame { FindStateSnapshot::capture(webView).frame({ }) };
    ASSERT_TRUE(mainFrame);
    EXPECT_WK_STREQ("", mainFrame->selectedText);
}

TEST_P(FindInteraction, HighlightedDecorationAfterMainFrameProcessSwapSelectsMatch)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), nil, htmlResources({
        { "/second"_s, "<p>hello</p><iframe src='https://d.com/second_child'></iframe>"_s },
        { "/second_child"_s, "<p>hello</p>"_s },
    }) };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    pid_t previousMainFrameProcessIdentifier { processIdentifier(webView, { }) };
    pid_t previousChildFrameProcessIdentifier { processIdentifier(webView, { 0 }) };
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    navigateMainFrame(webView, @"https://c.com/second");
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    for (pid_t newProcessIdentifier : { processIdentifier(webView, { }), processIdentifier(webView, { 0 }) }) {
        EXPECT_NE(newProcessIdentifier, previousMainFrameProcessIdentifier);
        EXPECT_NE(newProcessIdentifier, previousChildFrameProcessIdentifier);
    }

    auto ranges { find.performTextSearch(@"hello") };
    ASSERT_EQ([ranges count], 2u);
    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);
    auto mainFrame { FindStateSnapshot::capture(webView).frame({ }) };
    ASSERT_TRUE(mainFrame);
    EXPECT_WK_STREQ("hello", mainFrame->selectedText);

    find.decorateFoundTextRange([ranges lastObject], UITextSearchFoundTextStyleHighlighted);
    auto childFrame { FindStateSnapshot::capture(webView).frame({ 0 }) };
    ASSERT_TRUE(childFrame);
    EXPECT_WK_STREQ("hello", childFrame->selectedText);
}

TEST_P(FindInteraction, HighlightedDecorationAfterCrossSiteNavigationInPageWithOpenedWindowSelectsMatch)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello</p>"_s), GetParam(), configurationWithInternals(), htmlResources({
        { "/opened"_s, "<p>opened</p>"_s },
        { "/second"_s, "<p>hello</p><iframe src='https://a.com/second_child'></iframe>"_s },
        { "/second_child"_s, "<p>hello</p>"_s },
    }) };
    RetainPtr webView { page.webView() };
    RetainPtr uiDelegate { adoptNS([TestUIDelegate new]) };
    RetainPtr openedNavigationDelegate { adoptNS([TestNavigationDelegate new]) };
    [openedNavigationDelegate allowAnyTLSCertificate];
    __block RetainPtr<TestWKWebView> openedWebView;
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration]);
        [openedWebView setNavigationDelegate:openedNavigationDelegate];
        return openedWebView.get();
    };
    [webView setUIDelegate:uiDelegate];
    [webView configuration].preferences.javaScriptCanOpenWindowsAutomatically = YES;
    [webView evaluateJavaScript:@"window.open('https://a.com/opened')" completionHandler:nil];
    while (!openedWebView)
        Util::spinRunLoop();
    [openedNavigationDelegate waitForDidFinishNavigation];
    pid_t previousMainFrameProcessIdentifier { processIdentifier(webView, { }) };
    int mainFrameProcessOverlayCountBefore { pageOverlayCountInProcessOfFrame(webView, { }) };
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    navigateMainFrame(webView, @"https://c.com/second");
    ASSERT_TRUE(Util::waitFor([&] {
        return [[[webView mainFrame] childFrames] count] == 1;
    }));
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    ASSERT_EQ(processIdentifier(webView, { 0 }), previousMainFrameProcessIdentifier);
    int childFrameProcessOverlayCountChange { pageOverlayCountInProcessOfFrame(webView, { 0 }) - mainFrameProcessOverlayCountBefore };
    EXPECT_EQ(childFrameProcessOverlayCountChange, hasOwnProcess(webView, { 0 }) ? 0 : 1);

    find.didEndTextSearchOperation();
    auto ranges { find.performTextSearch(@"hello") };
    ASSERT_EQ([ranges count], 2u);
    find.decorateFoundTextRange([ranges lastObject], UITextSearchFoundTextStyleHighlighted);
    auto childFrame { FindStateSnapshot::capture(webView).frame({ 0 }) };
    ASSERT_TRUE(childFrame);
    EXPECT_WK_STREQ("hello", childFrame->selectedText);
}

TEST_P(FindInteraction, HighlightedDecorationAfterFindSessionBeginsWithoutRunningProcessSelectsMatch)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    FindInteractionTester find { webView };

    [webView _killWebContentProcessAndResetState];
    [webView didBeginTextSearchOperation];
    [webView reload];
    [webView _test_waitForDidFinishNavigationWhileIgnoringSSLErrors];
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);

    auto ranges { find.performTextSearch(@"hello") };
    ASSERT_EQ([ranges count], 2u);
    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);
    auto mainFrame { FindStateSnapshot::capture(webView).frame({ }) };
    ASSERT_TRUE(mainFrame);
    EXPECT_WK_STREQ("hello", mainFrame->selectedText);

    find.decorateFoundTextRange([ranges lastObject], UITextSearchFoundTextStyleHighlighted);
    auto childFrame { FindStateSnapshot::capture(webView).frame({ 0 }) };
    ASSERT_TRUE(childFrame);
    EXPECT_WK_STREQ("hello", childFrame->selectedText);
}

TEST_P(FindInteraction, ScrollRangeToVisible)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>top</p><p style='margin-top: 2000px'>hello</p>"_s), GetParam() };
    FindInteractionTester find { page.webView() };

    auto ranges = find.performTextSearch(@"hello");
    find.scrollRangeToVisible([ranges firstObject]);
    EXPECT_GT(FindStateSnapshot::capture(page.webView()).contentOffset.y, 1000);
}

TEST_P(FindInteraction, ReplaceRequiresEditableWebView)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p id='p'>hello</p>"_s), GetParam() };
    FindInteractionTester find { page.webView() };

    auto ranges = find.performTextSearch(@"hello");
    find.replaceFoundTextInRange([ranges firstObject], @"goodbye");
    EXPECT_WK_STREQ([page.webView() objectByEvaluatingJavaScript:@"p.textContent"], "hello");

    [page.webView() _setEditable:YES];
    ranges = find.performTextSearch(@"hello");
    find.replaceFoundTextInRange([ranges firstObject], @"goodbye");
    EXPECT_WK_STREQ([page.webView() objectByEvaluatingJavaScript:@"p.textContent"], "goodbye");
}

TEST_P(FindInteraction, RectForFoundTextRange)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello</p>"_s), GetParam() };
    FindInteractionTester find { page.webView() };

    auto rect = find.rectForFoundTextRange([find.performTextSearch(@"hello") firstObject]);
    EXPECT_FALSE(CGRectIsEmpty(rect));
}

TEST_P(FindInteraction, SearchAcrossCrossOriginFrames)
{
    FindTestPage page { FindTestFixtures::matchesInEveryFrame(), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 4u);
}

TEST_P(FindInteraction, NestedFrames)
{
    FindTestPage page { FindTestFixtures::nestedABA(), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 3u);
}

TEST_P(FindInteraction, HiddenChildFrame)
{
    FindTestPage page { FindTestFixtures::hiddenChildFrame(), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 1u);
}

TEST_P(FindInteraction, ChildFrameInZeroHeightClipper)
{
    FindTestPage page { FindTestFixtures::childFrameInZeroHeightClipper(), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 1u);
}

TEST_P(FindInteraction, AbsolutelyPositionedChildFrameInZeroHeightClipper)
{
    FindTestPage page { FindTestFixtures::absolutelyPositionedChildFrameInZeroHeightClipper(), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 2u);
}

TEST_P(FindInteraction, GrandchildOfChildFrameInZeroHeightClipper)
{
    FindTestPage page { FindTestFixtures::grandchildOfChildFrameInZeroHeightClipper(), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 1u);
}

TEST_P(FindInteraction, ZeroSizeChildFrame)
{
    FindTestPage page { FindTestFixtures::zeroSizeChildFrame(), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 2u);
}

TEST_P(FindInteraction, GrandchildOfHiddenChildFrame)
{
    FindTestPage page { FindTestFixtures::grandchildOfHiddenChildFrame(), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 1u);
}

TEST_P(FindInteraction, ShadowDOM)
{
    FindTestPage page { FindTestFixtures::shadowDOM(), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 1u);
}

TEST_P(FindInteraction, TextControls)
{
    FindTestPage page { FindTestFixtures::textControls(), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 2u);
}

TEST_P(FindInteraction, MatchAddedAfterSearch)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p id='p'>hello</p>"_s), GetParam() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"hello") count], 1u);
    [page.webView() objectByEvaluatingJavaScript:@"p.append(' hello')"];
    EXPECT_EQ([find.performTextSearch(@"hello") count], 2u);
}

TEST_P(FindInteraction, SearchFindsCaptionCueInCrossOriginFrame)
{
    FindTestPage page { FindTestFixtures::crossOriginChildWithCaptionedVideo(), GetParam(), FindTestFixtures::findInVideoConfiguration(), FindTestFixtures::captionedVideoResources() };
    FindInteractionTester find { page.webView() };

    auto ranges = find.performTextSearch(@"hello");
    EXPECT_EQ([ranges count], 2u);

    find.decorateFoundTextRange([ranges lastObject], UITextSearchFoundTextStyleHighlighted);
    RetainPtr childFrame = [page.webView() firstChildFrame];
    EXPECT_TRUE(Util::waitFor([&] {
        return std::abs([[page.webView() objectByEvaluatingJavaScript:@"document.querySelector('video').currentTime" inFrame:childFrame.get()] doubleValue] - 2) < 0.1;
    }));
}

#if ENABLE(UNIFIED_PDF)

TEST_P(FindInteraction, SearchAndRequestRectInPDF)
{
    FindTestPage page { "/test.pdf"_s, GetParam(), configurationForWebViewTestingUnifiedPDF(), FindTestFixtures::pdfResources() };
    FindInteractionTester find { page.webView() };

    auto ranges = find.performTextSearch(@"555");
    EXPECT_EQ([ranges count], 2u);

    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);
    // FIXME(326405): requestRectForFoundTextRange has no case for PDF matches.
    EXPECT_TRUE(CGRectIsEmpty(find.rectForFoundTextRange([ranges firstObject])));
}

TEST_P(FindInteraction, SearchInCrossOriginPDF)
{
    FindTestPage page { FindTestFixtures::crossOriginChildPDF(), GetParam(), configurationForWebViewTestingUnifiedPDF(), FindTestFixtures::pdfResources() };
    FindInteractionTester find { page.webView() };

    EXPECT_EQ([find.performTextSearch(@"555") count], 0u);
}

#endif // ENABLE(UNIFIED_PDF)

class FindInteractionMatchRects : public FindInteraction {
protected:
    // The overload below hides the shared frameIdentifier(WKFrameInfo *).
    static uint64_t frameIdentifier(WKFrameInfo *frame)
    {
        return TestWebKitAPI::frameIdentifier(frame);
    }

    static uint64_t frameIdentifier(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        return frameIdentifier(frameInfo(webView, path));
    }

    static RetainPtr<NSOrderedSet<UITextRange *>> decorateMatches(FindInteractionTester& find, NSString *query)
    {
        auto ranges { find.performTextSearch(query) };
        for (UITextRange *range in ranges.get())
            find.decorateFoundTextRange(range, UITextSearchFoundTextStyleFound);
        return ranges;
    }

    static void repaintEveryFrame(TestWKWebView *webView)
    {
        Vector<RetainPtr<_WKFrameTreeNode>> nodes { [webView mainFrame] };
        while (!nodes.isEmpty()) {
            RetainPtr node { nodes.takeLast() };
            for (_WKFrameTreeNode *childNode in [node childFrames])
                nodes.append(childNode);
            [webView objectByEvaluatingJavaScript:@"document.body.appendChild(document.createElement('div')).style.cssText = 'width: 20px; height: 20px; background-color: blue'" inFrame:[node info]];
        }
        [webView waitForNextPresentationUpdate];
    }
};

INSTANTIATE_TEST_SUITE_P(FindInPage, FindInteractionMatchRects, testing::Values(SiteIsolation::Off, SiteIsolation::On), [](auto& info) {
    return std::string { info.param == SiteIsolation::On ? "SiteIsolation" : "NoSiteIsolation" };
});

class FindInteractionMatchRectsWithSiteIsolation : public FindInteractionMatchRects { };

INSTANTIATE_TEST_SUITE_P(FindInPage, FindInteractionMatchRectsWithSiteIsolation, testing::Values(SiteIsolation::On), [](auto&) {
    return std::string { "SiteIsolation" };
});

TEST_P(FindInteractionMatchRects, AreRootContentsLayerRelative)
{
    FindTestPage page { FindTestFixtures::positionedMatchInEachFrameWithTail(), GetParam(), configurationWithFindOverlayInUIProcess() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    uint64_t mainFrameID { frameIdentifier(webView, { }) };
    uint64_t childFrameID { frameIdentifier(childFrame) };
    bool childHasOwnProcess { hasOwnProcess(webView, { 0 }) };
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    ASSERT_EQ([decorateMatches(find, @"hello") count], 2u);
    ASSERT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, childHasOwnProcess ? 1 : 2));
    CGRect mainRect { firstFindMatchRect(webView, mainFrameID) };
    EXPECT_NEAR(CGRectGetMinX(mainRect), 20, 1);
    EXPECT_NEAR(CGRectGetMinY(mainRect), 40, 1);
    CGRect childRect { CGRectNull };
    if (childHasOwnProcess) {
        EXPECT_TRUE(waitForFindMatchRectCount(webView, childFrameID, 1));
        childRect = firstFindMatchRect(webView, childFrameID);
        EXPECT_NEAR(CGRectGetMinX(childRect), 10, 1);
        EXPECT_NEAR(CGRectGetMinY(childRect), 30, 1);
    } else {
        auto rects { findMatchRects(webView, mainFrameID) };
        ASSERT_EQ(rects.size(), 2u);
        EXPECT_NEAR(CGRectGetMinX(rects[1]), 110, 1);
        EXPECT_NEAR(CGRectGetMinY(rects[1]), 230, 1);
    }

    unsigned long long mainLayerID { findMatchRectsLayerID(webView, mainFrameID) };
    EXPECT_NE(mainLayerID, 0u);
    RetainPtr<NSDictionary> mainLayerBounds { [webView _propertiesOfLayerWithID:mainLayerID][@"bounds"] };
    EXPECT_NOT_NULL(mainLayerBounds);
    EXPECT_TRUE(CGRectContainsRect(CGRectMake([mainLayerBounds.get()[@"x"] doubleValue], [mainLayerBounds.get()[@"y"] doubleValue], [mainLayerBounds.get()[@"width"] doubleValue], [mainLayerBounds.get()[@"height"] doubleValue]), mainRect));
    unsigned long long childLayerID { childHasOwnProcess ? findMatchRectsLayerID(webView, childFrameID) : 0 };
    if (childHasOwnProcess)
        EXPECT_NE(childLayerID, 0u);
    auto rectsBeforeScroll { findMatchRects(webView, mainFrameID) };

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollTo(0, 100); document.getElementById('tail').style.top = '3001px'; document.body.offsetHeight; scrollY"] intValue], 100);
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(std::ranges::equal(findMatchRects(webView, mainFrameID), rectsBeforeScroll, rectsAreNearlyEqual));
    if (childHasOwnProcess)
        EXPECT_TRUE(rectsAreNearlyEqual(firstFindMatchRect(webView, childFrameID), childRect));

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollTo(0, 300); document.getElementById('tail').style.top = '2001px'; document.body.offsetHeight; scrollY" inFrame:childFrame] intValue], 300);
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(rectsAreNearlyEqual(firstFindMatchRect(webView, mainFrameID), mainRect));
    EXPECT_EQ(findMatchRectsLayerID(webView, mainFrameID), mainLayerID);
    if (childHasOwnProcess) {
        EXPECT_TRUE(rectsAreNearlyEqual(firstFindMatchRect(webView, childFrameID), childRect));
        EXPECT_EQ(findMatchRectsLayerID(webView, childFrameID), childLayerID);
    } else
        EXPECT_EQ(findMatchRects(webView, mainFrameID).size(), 1u);
}

TEST_P(FindInteractionMatchRectsWithSiteIsolation, ClearedWhenFindSessionEnds)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithFindOverlayInUIProcess() };
    RetainPtr webView { page.webView() };
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    ASSERT_EQ([decorateMatches(find, @"hello") count], 2u);
    ASSERT_TRUE(waitForRectsInEachRootFrame(webView));
    EXPECT_EQ([webView _findMatchRectsByFrameForTesting].count, 2u);

    find.didEndTextSearchOperation();
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _findMatchRectsByFrameForTesting].count;
    }));
}

TEST_P(FindInteractionMatchRectsWithSiteIsolation, SentToProcessThatJoinsFindSession)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>nothing</p>"_s), GetParam(), configurationWithFindOverlayInUIProcess(), htmlResources({ { "/late"_s, "<p>hello</p>"_s } }) };
    RetainPtr webView { page.webView() };
    uint64_t mainFrameID { frameIdentifier(webView, { }) };
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    [webView objectByEvaluatingJavaScript:@"document.body.insertAdjacentHTML('beforeend', \"<iframe src='https://c.com/late'></iframe>\")"];
    ASSERT_TRUE(Util::waitFor([&] {
        RetainPtr childFrames { [[webView mainFrame] childFrames] };
        return [childFrames count] && [[webView objectByEvaluatingJavaScript:@"document.body?.textContent ?? ''" inFrame:[[childFrames firstObject] info]] isEqualToString:@"hello"];
    }));
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    uint64_t newFrameID { frameIdentifier(webView, { 0 }) };

    ASSERT_EQ([decorateMatches(find, @"hello") count], 1u);
    ASSERT_TRUE(waitForFindMatchRectCount(webView, newFrameID, 1));
    EXPECT_NULL(findMatchRectsEntry(webView, mainFrameID));
}

TEST_P(FindInteractionMatchRects, ClearedWhenPageEntersBackForwardCache)
{
    // A navigation to another site moves the main frame to another process, and the page is suspended for that swap.
    for (NSString *navigationURL : @[ @"/next", @"https://c.com/next" ]) {
        SCOPED_TRACE(String { navigationURL });
        bool isSameSite { static_cast<bool>([navigationURL hasPrefix:@"/"]) };
        FindTestPage page { FindTestFixtures::nestedABA(), GetParam(), configurationWithFindOverlayInUIProcess(), htmlResources({ { "/next"_s, "<p>next</p>"_s } }) };
        RetainPtr webView { page.webView() };
        ASSERT_TRUE([webView _isUsingBackForwardCache]);
        ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);

        RetainPtr grandchildFrame { frameInfo(webView, { 0, 0 }) };
        uint64_t mainFrameID { frameIdentifier(webView, { }) };
        uint64_t childFrameID { frameIdentifier(webView, { 0 }) };
        uint64_t grandchildFrameID { frameIdentifier(grandchildFrame) };
        pid_t mainFrameProcessIdentifier { [webView _webProcessIdentifier] };
        EXPECT_EQ([grandchildFrame _processIdentifier], mainFrameProcessIdentifier);
        [webView objectByEvaluatingJavaScript:@"window.loadedBeforeNavigation = true" inFrame:grandchildFrame];
        FindInteractionTester find { webView };

        find.didBeginTextSearchOperation();
        ASSERT_EQ([decorateMatches(find, @"hello") count], 3u);
        if (hasOwnProcess(webView, { 0 })) {
            ASSERT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 1));
            EXPECT_TRUE(waitForFindMatchRectCount(webView, childFrameID, 1));
            EXPECT_TRUE(waitForFindMatchRectCount(webView, grandchildFrameID, 1));
        } else
            ASSERT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 3));

        RetainPtr navigationDelegate { navigationDelegateAllowingAnyCertificate(webView) };
        [webView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", navigationURL] completionHandler:nil];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_EQ([webView _webProcessIdentifier] == mainFrameProcessIdentifier, isSameSite);
        [webView waitForNextPresentationUpdate];
        EXPECT_EQ([webView _findMatchRectsByFrameForTesting].count, 0u);

        [webView goBack];
        [navigationDelegate waitForDidFinishNavigation];
        ASSERT_TRUE(Util::waitFor([&] {
            return [[webView mainFrame].childFrames.firstObject childFrames].count == 1;
        }));
        EXPECT_EQ([webView _webProcessIdentifier], mainFrameProcessIdentifier);
        RetainPtr restoredGrandchildFrame { frameInfo(webView, { 0, 0 }) };
        EXPECT_EQ(frameIdentifier(restoredGrandchildFrame), grandchildFrameID);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.loadedBeforeNavigation === true" inFrame:restoredGrandchildFrame] boolValue]);

        // The markers were removed before the page entered the back/forward cache.
        repaintEveryFrame(webView);
        for (uint64_t frameID : { mainFrameID, childFrameID, grandchildFrameID })
            EXPECT_TRUE(findMatchRects(webView, frameID).isEmpty()) << frameID;
    }
}

TEST_P(FindInteractionMatchRects, ClearingDecoratedTextRemovesMatchRects)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithFindOverlayInUIProcess() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    uint64_t mainFrameID { frameIdentifier(webView, { }) };
    uint64_t childFrameID { frameIdentifier(webView, { 0 }) };
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    ASSERT_EQ([decorateMatches(find, @"hello") count], 2u);
    ASSERT_TRUE(waitForRectsInEachRootFrame(webView));

    find.clearAllDecoratedFoundText();
    repaintEveryFrame(webView);
    repaintEveryFrame(webView);
    EXPECT_TRUE(findMatchRects(webView, mainFrameID).isEmpty());
    EXPECT_TRUE(findMatchRects(webView, childFrameID).isEmpty());
}

TEST_P(FindInteractionMatchRectsWithSiteIsolation, FollowSameSiteIframeScrolledIntoView)
{
    // The main frame has no match, so its scroll invalidates no marker rects.
    FindTestPage page { FindTestFixtures::sameSiteChildFrameInScrollablePage(), GetParam(), configurationWithFindOverlayInUIProcess() };
    RetainPtr webView { page.webView() };
    uint64_t mainFrameID { frameIdentifier(webView, { }) };
    ASSERT_FALSE(hasOwnProcess(webView, { 0 }));
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    ASSERT_EQ([decorateMatches(find, @"hello") count], 1u);
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(findMatchRects(webView, mainFrameID).isEmpty());

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollTo(0, 200); scrollY"] intValue], 200);
    ASSERT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 1));
    CGRect rect { firstFindMatchRect(webView, mainFrameID) };
    EXPECT_NEAR(CGRectGetMinX(rect), 110, 1);
    EXPECT_NEAR(CGRectGetMinY(rect), 650, 2);
}

TEST_P(FindInteractionMatchRects, NormalDecorationRemovesMatchRect)
{
    FindTestPage page { { .body = "<p>nothing here</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p><p>hello</p>"_s } } }, GetParam(), configurationWithFindOverlayInUIProcess() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    uint64_t rootFrameID { frameIdentifier(webView, GetParam() == SiteIsolation::On ? Vector<unsigned> { 0 } : Vector<unsigned> { }) };
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    auto ranges { decorateMatches(find, @"hello") };
    ASSERT_EQ([ranges count], 2u);
    ASSERT_TRUE(waitForFindMatchRectCount(webView, rootFrameID, 2));

    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleNormal);
    EXPECT_TRUE(waitForFindMatchRectCount(webView, rootFrameID, 1));
}

TEST_P(FindInteractionMatchRectsWithSiteIsolation, ClearedOnProcessExit)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithFindOverlayInUIProcess() };
    RetainPtr webView { page.webView() };
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    pid_t childProcessIdentifier { processIdentifier(webView, { 0 }) };
    ASSERT_NE(childProcessIdentifier, 0);
    uint64_t mainFrameID { frameIdentifier(webView, { }) };
    uint64_t childFrameID { frameIdentifier(webView, { 0 }) };
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    ASSERT_EQ([decorateMatches(find, @"hello") count], 2u);
    ASSERT_TRUE(waitForRectsInEachRootFrame(webView));

    killProcessAndWaitForExit(childProcessIdentifier);
    [webView waitForNextPresentationUpdate];

    EXPECT_TRUE(Util::waitFor([&] {
        return !findMatchRectsEntry(webView, childFrameID);
    }));
    EXPECT_EQ(findMatchRects(webView, mainFrameID).size(), 1u);
}

TEST_P(FindInteractionMatchRectsWithSiteIsolation, ClearedWhenFrameCommitsInAnotherProcess)
{
    RetainPtr configuration { configurationWithFindOverlayInUIProcess() };
    EXPECT_TRUE(hasFeature(@"SiteIsolationSharedProcessEnabled"));
    setFeatureEnabled(configuration, @"SiteIsolationSharedProcessEnabled", false);
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configuration, htmlResources({ { "/next"_s, "<p>next</p>"_s } }) };
    RetainPtr webView { page.webView() };
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    pid_t childProcessIdentifier { processIdentifier(webView, { 0 }) };
    ASSERT_NE(childProcessIdentifier, 0);
    uint64_t mainFrameID { frameIdentifier(webView, { }) };
    uint64_t childFrameID { frameIdentifier(webView, { 0 }) };
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    ASSERT_EQ([decorateMatches(find, @"hello") count], 2u);
    ASSERT_TRUE(waitForRectsInEachRootFrame(webView));

    RetainPtr navigationDelegate { navigationDelegateAllowingAnyCertificate(webView) };
    {
        StoppedProcess stoppedChild { childProcessIdentifier };
        [webView evaluateJavaScript:@"document.querySelector('iframe').src = 'https://c.com/next'" completionHandler:nil];
        [navigationDelegate waitForDidFinishLoadInSubframe];
        [webView waitForNextPresentationUpdate];

        RetainPtr committedChildFrame { [webView firstChildFrame] };
        EXPECT_EQ(frameIdentifier(committedChildFrame), childFrameID);
        EXPECT_NE([committedChildFrame _processIdentifier], childProcessIdentifier);
        EXPECT_NULL(findMatchRectsEntry(webView, childFrameID));
        // The provisional load runs in the c.com process, so the main frame's process removes no marker.
        EXPECT_EQ(findMatchRects(webView, mainFrameID).size(), 1u);
    }

    [webView waitForNextPresentationUpdate];
    EXPECT_NULL(findMatchRectsEntry(webView, childFrameID));
    EXPECT_EQ(findMatchRects(webView, mainFrameID).size(), 1u);
}

TEST_P(FindInteractionMatchRects, NotResentWhenMarkedAgain)
{
    FindTestPage page { FindTestFixtures::paragraphsInThreeCrossSiteFrames(), GetParam(), configurationWithFindOverlayInUIProcess() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    Vector<std::pair<uint64_t, size_t>> rootsAndRectCounts;
    if (GetParam() == SiteIsolation::On) {
        for (unsigned index = 0; index < 3; ++index)
            rootsAndRectCounts.append({ frameIdentifier(webView, { index }), index + 3 });
    } else
        rootsAndRectCounts.append({ frameIdentifier(webView, { }), 12 });
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    auto ranges { decorateMatches(find, @"hello") };
    ASSERT_EQ([ranges count], 12u);
    for (auto [frameID, rectCount] : rootsAndRectCounts)
        ASSERT_TRUE(waitForFindMatchRectCount(webView, frameID, rectCount));
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
    auto receivedCounts { rootsAndRectCounts.map([&](auto& rootAndRectCount) {
        return receivedFindOverlayDataCount(webView, rootAndRectCount.first);
    }) };

    for (UITextRange *range in ranges.get()) {
        find.decorateFoundTextRange(range, UITextSearchFoundTextStyleHighlighted);
        find.decorateFoundTextRange(range, UITextSearchFoundTextStyleFound);
    }
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
    for (size_t index = 0; index < rootsAndRectCounts.size(); ++index) {
        auto [frameID, rectCount] { rootsAndRectCounts[index] };
        EXPECT_EQ(receivedFindOverlayDataCount(webView, frameID), receivedCounts[index]) << index;
        auto rects { findMatchRectsInPayloadOrder(webView, frameID) };
        EXPECT_EQ(rects.size(), rectCount) << index;
        EXPECT_TRUE(std::ranges::is_sorted(rects, { }, [](const CGRect& rect) {
            return std::pair { CGRectGetMinY(rect), CGRectGetMinX(rect) };
        })) << index;
    }
}

TEST_P(FindInteractionMatchRects, SentOnlyWhileFindOverlayIsRequested)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithFindOverlayInUIProcess() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    uint64_t mainFrameID { frameIdentifier(webView, { }) };
    uint64_t childFrameID { frameIdentifier(webView, { 0 }) };
    FindInteractionTester find { webView };

    ASSERT_EQ([decorateMatches(find, @"hello") count], 2u);
    unsigned long updatesWithLayerChanges { [webView _countOfUpdatesWithLayerChanges] };
    repaintEveryFrame(webView);
    repaintEveryFrame(webView);
    EXPECT_GE([webView _countOfUpdatesWithLayerChanges], updatesWithLayerChanges + (GetParam() == SiteIsolation::On ? 4 : 2));
    EXPECT_EQ([webView _findMatchRectsByFrameForTesting].count, 0u);

    [webView _addLayerForFindOverlay];
    ASSERT_TRUE(Util::waitFor([&] {
        return !![webView _layerForFindOverlay];
    }));
    if (GetParam() == SiteIsolation::On) {
        ASSERT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 1));
        repaintEveryFrame(webView);
        EXPECT_NULL(findMatchRectsEntry(webView, childFrameID));
    } else
        ASSERT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 2));

    [webView _removeLayerForFindOverlay];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _findMatchRectsByFrameForTesting].count;
    }));
}

#endif // HAVE(UIFINDINTERACTION)

struct FindOverlayPageOptions {
    CGFloat deviceScale { 0 };
    bool acceleratedDrawing { true };
    bool siteIsolationSharedProcess { true };
    // std::nullopt leaves FindOverlayInUIProcessEnabled and AlwaysUseFindOverlayInUIProcess at their defaults.
    std::optional<bool> findOverlayInUIProcess { true };
    bool editable { false };
    bool withInternals { false };
    bool unifiedPDF { false };
    bool mobileContentMode { false };
};

class FindInteractionOverlay : public FindInteraction {
protected:
    using PageOptions = FindOverlayPageOptions;

    static constexpr CGRect documentOverlayStrokeRect { { FindTestFixtures::documentOverlayStrokePoint.x - 3, FindTestFixtures::documentOverlayStrokePoint.y - 3 }, { 6, 6 } };
    static constexpr Seconds matchTimeout { 5_s };

    enum class SampleKind : uint8_t { Hole, Background, Undimmed };
    struct Sample {
        String description;
        CGRect rect;
        SampleKind kind;
    };

    static Sample background(const String& description, CGPoint point)
    {
        return { description, CGRectMake(point.x - 1, point.y - 1, 2, 2), SampleKind::Background };
    }

    static Sample holeAround(const String& description, CGPoint point)
    {
        return { description, CGRectMake(point.x - 3, point.y - 3, 6, 6), SampleKind::Hole };
    }

    static int tolerance(const Sample& sample)
    {
        return sample.kind == SampleKind::Background ? 2 : 3;
    }

    static double largestChannelDifference(const LayerTreeComposite::MeanColor& color, const LayerTreeComposite::MeanColor& otherColor)
    {
        return std::max({ std::abs(color.red - otherColor.red), std::abs(color.green - otherColor.green), std::abs(color.blue - otherColor.blue) });
    }

    static LayerTreeComposite::MeanColor dimmed(const LayerTreeComposite::MeanColor& color)
    {
        auto dimmedChannel { [](double value) {
            return static_cast<double>(channelValueBlendedWithFindOverlayColor(static_cast<int>(std::lround(value))));
        } };
        return { dimmedChannel(color.red), dimmedChannel(color.green), dimmedChannel(color.blue) };
    }

    static String colorDescription(const LayerTreeComposite::MeanColor& color)
    {
        return makeString("rgb("_s, std::lround(color.red), ", "_s, std::lround(color.green), ", "_s, std::lround(color.blue), ')');
    }

    static String rectDescription(CGRect rect)
    {
        return makeString('(', CGRectGetMinX(rect), ", "_s, CGRectGetMinY(rect), ", "_s, CGRectGetWidth(rect), ", "_s, CGRectGetHeight(rect), ')');
    }

    static LayerTreeComposite::MeanColor expectedColor(const Sample& sample, const LayerTreeComposite& page)
    {
        auto pageColor { page.meanColorInRect(sample.rect) };
        return sample.kind == SampleKind::Background ? dimmed(pageColor) : pageColor;
    }

    // A hole sample must cover drawn text, or it cannot tell a hole from a missing background.
    static bool hasDrawnContent(const LayerTreeComposite& page, CGRect rect)
    {
        auto pixelIndex { [&page](CGFloat coordinate, size_t pixelCount) {
            return static_cast<size_t>(std::clamp<CGFloat>(std::round(coordinate * page.scale), 0, pixelCount));
        } };
        int darkest { 255 };
        int lightest { 0 };
        for (size_t y = pixelIndex(CGRectGetMinY(rect), page.height); y < pixelIndex(CGRectGetMaxY(rect), page.height); ++y) {
            for (size_t x = pixelIndex(CGRectGetMinX(rect), page.width); x < pixelIndex(CGRectGetMaxX(rect), page.width); ++x) {
                int red { page.pixels[(y * page.width + x) * 4] };
                darkest = std::min(darkest, red);
                lightest = std::max(lightest, red);
            }
        }
        return lightest - darkest > 64;
    }

    // A web view can draw the tiles that a scroll exposes a moment after its presentation update.
    static void expectHoleSamplesCoverDrawnText(TestWKWebView *webView, const Vector<Sample>& samples)
    {
        waitUntil(MonotonicTime::now() + matchTimeout, [&] {
            auto page { compositeLayerTree(webView, FindOverlayInComposite::Excluded) };
            return std::ranges::all_of(samples, [&](auto& sample) {
                return sample.kind != SampleKind::Hole || hasDrawnContent(page, sample.rect);
            });
        });
        auto page { compositeLayerTree(webView, FindOverlayInComposite::Excluded) };
        for (auto& sample : samples) {
            if (sample.kind == SampleKind::Hole)
                EXPECT_TRUE(hasDrawnContent(page, sample.rect)) << sample.description << " at " << sample.rect << " covers no drawn text in the reference";
        }
    }

    static bool showsHolesAndBackground(TestWKWebView *webView, const Vector<Sample>& samples)
    {
        auto composite { compositeLayerTree(webView) };
        auto page { compositeLayerTree(webView, FindOverlayInComposite::Excluded) };
        return std::ranges::all_of(samples, [&](auto& sample) {
            return largestChannelDifference(composite.meanColorInRect(sample.rect), expectedColor(sample, page)) <= tolerance(sample);
        });
    }

    static bool expectShowsHolesAndBackground(TestWKWebView *webView, const Vector<Sample>& samples, ASCIILiteral webViewDescription)
    {
        if (waitUntil(MonotonicTime::now() + matchTimeout, [&] { return showsHolesAndBackground(webView, samples); }))
            return true;

        auto composite { compositeLayerTree(webView) };
        auto page { compositeLayerTree(webView, FindOverlayInComposite::Excluded) };
        for (auto& sample : samples) {
            auto color { composite.meanColorInRect(sample.rect) };
            auto expected { expectedColor(sample, page) };
            EXPECT_LE(largestChannelDifference(color, expected), tolerance(sample)) << webViewDescription << ", " << sample.description << " at " << sample.rect << ": " << colorDescription(color) << " where the page under the find overlay is " << colorDescription(page.meanColorInRect(sample.rect));
        }
        return false;
    }

#if HAVE(UIFINDINTERACTION)
    static bool waitForFindOverlayToFadeIn(TestWKWebView *webView)
    {
        __block bool hasStatistics { false };
        [webView _findOverlayStatisticsForTesting:^(NSDictionary<NSString *, NSNumber *> *) {
            hasStatistics = true;
        }];
        Util::run(&hasStatistics);
        return Util::waitFor([&] {
            RetainPtr layer { [webView _layerForFindOverlay] };
            if (!layer || [layer opacity] != 1 || [layer animationForKey:@"findOverlayFadeIn"])
                return false;
            // The views outside the content view stay transparent until the fade in begins.
            auto outsideViews { findOverlaysOutsideContentView(webView) };
            return !outsideViews.isEmpty() && std::ranges::all_of(outsideViews, [](auto& view) {
                return [view layer].opacity == 1;
            });
        });
    }

    // A presentation update after every match would make the tests with many matches time out.
    static RetainPtr<NSOrderedSet<UITextRange *>> decorateEveryMatchBeforeOneUpdate(TestWKWebView *webView, FindInteractionTester& find, NSString *query)
    {
        auto ranges { find.performTextSearch(query) };
        for (UITextRange *range in ranges.get())
            [webView decorateFoundTextRange:range inDocument:nil usingStyle:UITextSearchFoundTextStyleFound];
        [webView waitForNextPresentationUpdate];
        return ranges;
    }

    static RetainPtr<NSOrderedSet<UITextRange *>> decorateEveryMatch(FindInteractionTester& find, NSString *query)
    {
        auto ranges { find.performTextSearch(query) };
        for (UITextRange *range in ranges.get())
            find.decorateFoundTextRange(range, UITextSearchFoundTextStyleFound);
        return ranges;
    }

    // UITextSearchingFindSession clears the decorations before it decorates the results of a new search.
    static RetainPtr<NSOrderedSet<UITextRange *>> clearAndDecorateEveryMatch(FindInteractionTester& find, NSString *query)
    {
        find.clearAllDecoratedFoundText();
        return decorateEveryMatch(find, query);
    }
#endif

    static CGRect matchRect(TestWKWebView *webView, const Vector<unsigned>& path, NSString *text, unsigned occurrence)
    {
        CGRect rect { CGRectNull };
        for (auto clientRect : matchRectsInWebView(webView, path, text, occurrence))
            rect = CGRectUnion(rect, clientRect);
        return rect;
    }

    static CGPoint textCenterInFrame(TestWKWebView *webView, const Vector<unsigned>& path, NSString *selector)
    {
        RetainPtr<NSArray<NSNumber *>> center { [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"(() => {"
            "const range = document.createRange();"
            "range.selectNodeContents(document.querySelector('%@'));"
            "const rect = range.getBoundingClientRect();"
            "return [rect.x + rect.width / 2, rect.y + rect.height / 2];"
            "})()", selector] inFrame:frameInfo(webView, path)] };
        return CGPointMake(center[0].doubleValue, center[1].doubleValue);
    }

    struct RegionDifference {
        size_t comparedPixelCount { 0 };
        size_t differingPixelCount { 0 };
        int largestDifference { 0 };
        CGPoint largestDifferencePoint { };
        int testedRed { 0 };
        int referenceRed { 0 };
        int pageRed { 0 };
    };

    // Pixels that differ before the find are left out so that only the find overlay is compared.
    static RegionDifference regionDifference(const LayerTreeComposite& tested, const LayerTreeComposite& reference, const LayerTreeComposite& testedBefore, const LayerTreeComposite& referenceBefore, CGRect rect, int tolerance, const LayerTreeComposite* testedPage = nullptr)
    {
        RegionDifference difference;
        for (auto* composite : { &reference, &testedBefore, &referenceBefore }) {
            if (composite->width != tested.width || composite->height != tested.height || composite->scale != tested.scale) {
                difference.differingPixelCount = std::numeric_limits<size_t>::max();
                return difference;
            }
        }
        auto pixelIndex { [&tested](CGFloat coordinate, size_t pixelCount) {
            return static_cast<size_t>(std::clamp<CGFloat>(std::round(coordinate * tested.scale), 0, pixelCount));
        } };
        auto channelDifference { [](const LayerTreeComposite& composite, const LayerTreeComposite& otherComposite, size_t index) {
            int result { 0 };
            for (size_t channel = 0; channel < 3; ++channel)
                result = std::max(result, std::abs(int { composite.pixels[index + channel] } - int { otherComposite.pixels[index + channel] }));
            return result;
        } };
        for (size_t y = pixelIndex(CGRectGetMinY(rect), tested.height); y < pixelIndex(CGRectGetMaxY(rect), tested.height); ++y) {
            for (size_t x = pixelIndex(CGRectGetMinX(rect), tested.width); x < pixelIndex(CGRectGetMaxX(rect), tested.width); ++x) {
                size_t index { (y * tested.width + x) * 4 };
                if (channelDifference(testedBefore, referenceBefore, index))
                    continue;
                ++difference.comparedPixelCount;
                int pixelDifference { channelDifference(tested, reference, index) };
                if (pixelDifference > tolerance)
                    ++difference.differingPixelCount;
                if (pixelDifference > difference.largestDifference) {
                    difference.largestDifference = pixelDifference;
                    difference.largestDifferencePoint = CGPointMake(x / tested.scale, y / tested.scale);
                    difference.testedRed = tested.pixels[index];
                    difference.referenceRed = reference.pixels[index];
                    if (testedPage && testedPage->pixels.size() == tested.pixels.size())
                        difference.pageRed = testedPage->pixels[index];
                }
            }
        }
        return difference;
    }

    struct HighlightSample {
        ASCIILiteral description;
        CGRect rect;
    };

    static bool isMeanHighlightColor(const LayerTreeComposite::MeanColor& color)
    {
        return color.red >= 250 && std::abs(color.green - highlightColor.resolved().green) <= 4 && std::abs(color.blue - highlightColor.resolved().blue) <= 4;
    }

    // TextIndicator adds a margin of 1 point to each line of the match, and the highlight has rounded corners.
    static Vector<HighlightSample> wrappedMatchHighlightSamples(TestWKWebView *webView, const Vector<unsigned>& path, unsigned occurrence = 0)
    {
        auto lines { matchRectsInWebView(webView, path, @"matching text", occurrence) };
        EXPECT_EQ(lines.size(), 2u) << "the samples assume that the highlighted match wraps to two lines";
        if (lines.size() != 2)
            return { };
        CGRect first { lines[0] };
        CGRect second { lines[1] };
        return {
            { "in TextIndicator's margin right of the first line's text"_s, CGRectMake(CGRectGetMaxX(first), CGRectGetMinY(first) + 9, 1, 1) },
            { "first line of the highlighted match"_s, CGRectInset(first, 1, 1) },
            { "between the two lines"_s, CGRectMake(CGRectGetMinX(first) + 20, CGRectGetMaxY(first) + 1, 1, 1) },
            { "top left corner of the highlight"_s, CGRectMake(CGRectGetMinX(first) - 1, CGRectGetMinY(first) - 1, 1, 1) },
            { "right of the second line and below the first line"_s, CGRectMake(CGRectGetMaxX(second) + 22, CGRectGetMinY(second) + 12, 1, 1) },
            { "in TextIndicator's margin above the first line's text"_s, CGRectMake(CGRectGetMinX(first) + 4, CGRectGetMinY(first) - 1, CGRectGetWidth(first) - 8, 1) },
        };
    }

    static Vector<HighlightSample> oneLineHighlightSamples(TestWKWebView *webView, const Vector<unsigned>& path, NSString *text, unsigned occurrence = 0)
    {
        CGRect rect { matchRect(webView, path, text, occurrence) };
        EXPECT_FALSE(CGRectIsNull(rect));
        return {
            { "in TextIndicator's margin right of the text"_s, CGRectMake(CGRectGetMaxX(rect), CGRectGetMidY(rect) - 0.5, 1, 1) },
            { "text of the highlighted match"_s, CGRectInset(rect, 1, 1) },
            { "top left corner of the highlight"_s, CGRectMake(CGRectGetMinX(rect) - 1, CGRectGetMinY(rect) - 1, 1, 1) },
            { "in TextIndicator's margin above the text"_s, CGRectMake(CGRectGetMinX(rect) + 4, CGRectGetMinY(rect) - 1, CGRectGetWidth(rect) - 8, 1) },
        };
    }

    static CGPoint firstLineCenter(TestWKWebView *webView, const Vector<unsigned>& path, NSString *text, unsigned occurrence = 0)
    {
        auto lines { matchRectsInWebView(webView, path, text, occurrence) };
        EXPECT_FALSE(lines.isEmpty());
        return lines.isEmpty() ? CGPointZero : CGPointMake(CGRectGetMidX(lines[0]), CGRectGetMidY(lines[0]));
    }

    static bool textIndicatorRectContainsCenterOf(TestWKWebView *webView, CGRect rect)
    {
        CGRect textIndicatorRect { [webView _findOverlayTextIndicatorRectForTesting] };
        return !CGRectIsNull(textIndicatorRect) && CGRectContainsPoint(textIndicatorRect, CGPointMake(CGRectGetMidX(rect), CGRectGetMidY(rect)));
    }

    static CALayer *textIndicatorLayer(CALayer *layer)
    {
        if ([layer.name hasSuffix:@"Find overlay text indicator"])
            return layer;
        for (CALayer *sublayer in layer.sublayers) {
            if (CALayer *textIndicator = textIndicatorLayer(sublayer))
                return textIndicator;
        }
        return nil;
    }

    static void unitePaintedTiles(CALayer *layer, CALayer *containerLayer, CGRect& rect)
    {
        for (CALayer *sublayer in layer.sublayers) {
            if ([sublayer.name hasPrefix:@"tile at "] && sublayer.contents)
                rect = CGRectUnion(rect, [containerLayer convertRect:sublayer.bounds fromLayer:sublayer]);
            unitePaintedTiles(sublayer, containerLayer, rect);
        }
    }

#if HAVE(UIFINDINTERACTION)
    static CGRect paintedTextIndicatorRect(TestWKWebView *webView)
    {
        RetainPtr textIndicator { textIndicatorLayer([webView _layerForFindOverlay]) };
        CGRect rect { CGRectNull };
        if (textIndicator)
            unitePaintedTiles(textIndicator, [textIndicator superlayer].superlayer, rect);
        return rect;
    }
#endif

    static unsigned textIndicatorLayerCount(TestWKWebView *webView)
    {
        auto layers { findOverlayLayerStates(webView) };
        return layers.size() == 1 ? layers[0].textIndicatorLayerCount : 0;
    }

    // The text indicator's TileController shows the painted text indicator in a tile below the text indicator layer.
    static id tileContents(CALayer *layer)
    {
        if ([layer.name hasPrefix:@"tile at "] && layer.contents)
            return layer.contents;
        for (CALayer *sublayer in layer.sublayers) {
            if (id contents = tileContents(sublayer))
                return contents;
        }
        return nil;
    }

    static id textIndicatorContents(CALayer *layer)
    {
        if ([layer.name hasSuffix:@"Find overlay text indicator"])
            return tileContents(layer);
        for (CALayer *sublayer in layer.sublayers) {
            if (id contents = textIndicatorContents(sublayer))
                return contents;
        }
        return nil;
    }

#if HAVE(UIFINDINTERACTION)
    static id textIndicatorContents(TestWKWebView *webView)
    {
        return textIndicatorContents([webView _layerForFindOverlay]);
    }
#endif

    class PagePair {
        WTF_MAKE_NONCOPYABLE(PagePair);
    public:
        PagePair(const FrameSpec& root, SiteIsolation siteIsolation, const PageOptions& options = { }, const HTTPServer::ResponseMap& resources = { })
            : m_reference { root, SiteIsolation::Off, configuration(options, IsReference::Yes), HTTPServer::ResponseMap { resources } }
            , m_tested { root, siteIsolation, configuration(options, IsReference::No), HTTPServer::ResponseMap { resources } }
            , m_usesAcceleratedDrawing { options.acceleratedDrawing }
        {
            prepare(options);
        }

        PagePair(const String& path, const HTTPServer::ResponseMap& resources, SiteIsolation siteIsolation, const PageOptions& options = { })
            : m_reference { path, SiteIsolation::Off, configuration(options, IsReference::Yes), HTTPServer::ResponseMap { resources } }
            , m_tested { path, siteIsolation, configuration(options, IsReference::No), HTTPServer::ResponseMap { resources } }
            , m_usesAcceleratedDrawing { options.acceleratedDrawing }
        {
            prepare(options);
        }

        TestWKWebView *testedWebView() const { return m_tested.webView(); }
        TestWKWebView *referenceWebView() const { return m_reference.webView(); }

#if HAVE(UIFINDINTERACTION)
        void forEachWebView(NOESCAPE const Function<void(TestWKWebView *, FindInteractionTester&)>& step)
        {
            step(referenceWebView(), *m_referenceFind);
            step(testedWebView(), *m_testedFind);
        }

        void beginFindSessionAndDecorateEveryMatch(NSString *query, NSUInteger expectedMatchCount)
        {
            forEachWebView([&](TestWKWebView *, FindInteractionTester& find) {
                find.didBeginTextSearchOperation();
                EXPECT_EQ([decorateEveryMatch(find, query) count], expectedMatchCount);
            });
        }
#endif

        void expectFramesHaveOwnProcessWithSiteIsolation(SiteIsolation siteIsolation, const Vector<Vector<unsigned>>& paths) const
        {
            for (auto& path : paths) {
                EXPECT_FALSE(hasOwnProcess(referenceWebView(), path));
                EXPECT_EQ(hasOwnProcess(testedWebView(), path), siteIsolation == SiteIsolation::On);
            }
        }

        Sample hole(const String& description, const Vector<unsigned>& path, NSString *text, unsigned occurrence = 0) const
        {
            CGRect rect { matchRect(referenceWebView(), path, text, occurrence) };
            CGRect testedRect { matchRect(testedWebView(), path, text, occurrence) };
            EXPECT_FALSE(CGRectIsNull(rect)) << description;
            EXPECT_TRUE(rectsAreNearlyEqual(rect, testedRect)) << description << " is at " << rect << " in the reference and at " << testedRect;
            return { description, CGRectInset(rect, 1, 1), SampleKind::Hole };
        }

        void installMockDocumentOverlay()
        {
            for (TestWKWebView *webView : { referenceWebView(), testedWebView() }) {
                EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"!!window.internals.installMockPageOverlay('document')"] boolValue]);
                [webView waitForNextPresentationUpdate];
            }
        }

        void captureBeforeFind()
        {
            m_testedBefore = compositeLayerTree(testedWebView());
            m_referenceBefore = compositeLayerTree(referenceWebView());
        }

#if HAVE(UIFINDINTERACTION)
        void expectMatchesReference(const Vector<Sample>& samples, TestWKWebView *tested = nil) const
        {
            if (!tested)
                tested = testedWebView();
            ASSERT_TRUE(waitForFindOverlayToFadeIn(referenceWebView())) << "the reference shows no find overlay";
            expectHoleSamplesCoverDrawnText(referenceWebView(), samples);
            ASSERT_TRUE(expectShowsHolesAndBackground(referenceWebView(), samples, "the reference"_s));
            auto reference { compositeLayerTree(referenceWebView()) };

            EXPECT_TRUE(waitForFindOverlayToFadeIn(tested));
            expectTestedMatchesReference(tested, reference, samples);
        }

        void expectRegionMatchesReference(CGRect rect, int tolerance, const Vector<Sample>& samples) const
        {
            ASSERT_TRUE(m_testedBefore && m_referenceBefore) << "captureBeforeFind() was not called";
            ASSERT_TRUE(waitForFindOverlayToFadeIn(referenceWebView())) << "the reference shows no find overlay";
            expectHoleSamplesCoverDrawnText(referenceWebView(), samples);
            ASSERT_TRUE(expectShowsHolesAndBackground(referenceWebView(), samples, "the reference"_s));
            auto reference { compositeLayerTree(referenceWebView()) };

            EXPECT_TRUE(waitForFindOverlayToFadeIn(testedWebView()));
            expectRegionMatches(reference, rect, tolerance);
        }

        void beginFindSessionAndHighlightMatch(NSString *query, NSUInteger expectedMatchCount, NSUInteger highlightedMatchIndex)
        {
            forEachWebView([&](TestWKWebView *, FindInteractionTester& find) {
                find.didBeginTextSearchOperation();
                auto ranges { decorateEveryMatch(find, query) };
                EXPECT_EQ([ranges count], expectedMatchCount);
                if (highlightedMatchIndex < [ranges count])
                    find.decorateFoundTextRange([ranges objectAtIndex:highlightedMatchIndex], UITextSearchFoundTextStyleHighlighted);
            });
        }

        void expectHighlightedMatchMatchesReference(const Vector<HighlightSample>& samples, const String& step = { }) const
        {
            ASSERT_TRUE(waitForFindOverlayToFadeIn(referenceWebView())) << "the reference shows no find overlay";
            EXPECT_TRUE(waitForFindOverlayToFadeIn(testedWebView()));
            expectHighlightSamplesMatchReference(samples, step);
        }
#endif

        void expectHighlightSamplesMatchReference(const Vector<HighlightSample>& samples, const String& step = { }) const
        {
            ASSERT_FALSE(samples.isEmpty());
            ASSERT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
                return isMeanHighlightColor(compositeLayerTree(referenceWebView()).meanColorInRect(samples[0].rect));
            })) << step << ": the reference shows no highlight " << samples[0].description << " at " << rectDescription(samples[0].rect);
            auto reference { compositeLayerTree(referenceWebView()) };

            waitUntil(MonotonicTime::now() + matchTimeout, [&] {
                auto tested { compositeLayerTree(testedWebView()) };
                return std::ranges::all_of(samples, [&](auto& sample) {
                    return largestChannelDifference(tested.meanColorInRect(sample.rect), reference.meanColorInRect(sample.rect)) <= 3;
                });
            });
            auto tested { compositeLayerTree(testedWebView()) };
            auto page { compositeLayerTree(testedWebView(), FindOverlayInComposite::Excluded) };
            for (auto& sample : samples) {
                auto color { tested.meanColorInRect(sample.rect) };
                auto referenceColor { reference.meanColorInRect(sample.rect) };
                auto description { makeString(step, step.isEmpty() ? ""_s : ", "_s, String { sample.description }, " at "_s, rectDescription(sample.rect), ": "_s, colorDescription(color), ", the reference "_s, colorDescription(referenceColor), ", the page under the find overlay "_s, colorDescription(page.meanColorInRect(sample.rect))) };
                EXPECT_NEAR(color.red, referenceColor.red, 3) << description;
                EXPECT_NEAR(color.green, referenceColor.green, 3) << description;
                EXPECT_NEAR(color.blue, referenceColor.blue, 3) << description;
            }
        }

        // For a FindController find, the reference draws the find overlay as a page overlay, so the captures before the find
        // show the page under the find overlay.
        void expectMatchesReferenceAfterFind(const Vector<Sample>& samples) const
        {
            ASSERT_TRUE(m_testedBefore && m_referenceBefore) << "captureBeforeFind() was not called";
            for (auto& sample : samples) {
                if (sample.kind == SampleKind::Hole)
                    EXPECT_TRUE(hasDrawnContent(*m_referenceBefore, sample.rect)) << sample.description << " at " << sample.rect << " covers no drawn text in the reference";
            }
            ASSERT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
                auto reference { compositeLayerTree(referenceWebView()) };
                return std::ranges::all_of(samples, [&](auto& sample) {
                    return largestChannelDifference(reference.meanColorInRect(sample.rect), expectedColor(sample, *m_referenceBefore)) <= tolerance(sample);
                });
            })) << "the reference shows no find overlay";
            expectTestedMatchesReference(testedWebView(), compositeLayerTree(referenceWebView()), samples, &*m_testedBefore);
        }

        void expectRegionMatchesReferenceAfterFind(CGRect rect, int tolerance, const Vector<Sample>& samples) const
        {
            ASSERT_TRUE(m_testedBefore && m_referenceBefore) << "captureBeforeFind() was not called";
            expectMatchesReferenceAfterFind(samples);
            expectRegionMatches(compositeLayerTree(referenceWebView()), rect, tolerance);
        }

    private:
        void expectTestedMatchesReference(TestWKWebView *tested, const LayerTreeComposite& reference, const Vector<Sample>& samples, const LayerTreeComposite* testedBefore = nullptr) const
        {
            waitUntil(MonotonicTime::now() + matchTimeout, [&] {
                auto composite { compositeLayerTree(tested) };
                return std::ranges::all_of(samples, [&](auto& sample) {
                    return largestChannelDifference(composite.meanColorInRect(sample.rect), reference.meanColorInRect(sample.rect)) <= tolerance(sample);
                });
            });
            auto composite { compositeLayerTree(tested) };
            std::optional<LayerTreeComposite> pageUnderFindOverlay;
            if (!testedBefore)
                pageUnderFindOverlay = compositeLayerTree(tested, FindOverlayInComposite::Excluded);
            const LayerTreeComposite& page { testedBefore ? *testedBefore : *pageUnderFindOverlay };
            for (auto& sample : samples) {
                auto color { composite.meanColorInRect(sample.rect) };
                auto referenceColor { reference.meanColorInRect(sample.rect) };
                EXPECT_LE(largestChannelDifference(color, referenceColor), tolerance(sample)) << sample.description << " at " << sample.rect << ": " << colorDescription(color) << ", the reference " << colorDescription(referenceColor) << (testedBefore ? ", before the find " : ", the page under the find overlay ") << colorDescription(page.meanColorInRect(sample.rect));
            }
        }

        void expectRegionMatches(const LayerTreeComposite& reference, CGRect rect, int tolerance) const
        {
            waitUntil(MonotonicTime::now() + matchTimeout, [&] {
                return matchesReference(regionDifference(compositeLayerTree(testedWebView()), reference, *m_testedBefore, *m_referenceBefore, rect, tolerance));
            });
            auto testedPage { compositeLayerTree(testedWebView(), FindOverlayInComposite::Excluded) };
            auto difference { regionDifference(compositeLayerTree(testedWebView()), reference, *m_testedBefore, *m_referenceBefore, rect, tolerance, &testedPage) };
            ::testing::Message description;
            description << difference.differingPixelCount << " of " << difference.comparedPixelCount << " device pixels in " << rect << " differ by more than " << tolerance << "; the largest difference is " << difference.largestDifference << " at (" << difference.largestDifferencePoint.x << ", " << difference.largestDifferencePoint.y << "), red " << difference.testedRed << ", the reference " << difference.referenceRed << ", the page under the find overlay " << difference.pageRed;
            ASSERT_GT(difference.comparedPixelCount, 0u) << description;
            if (!m_usesAcceleratedDrawing) {
                EXPECT_EQ(difference.differingPixelCount, 0u) << description;
                return;
            }
            EXPECT_LE(difference.largestDifference, maximumRasterizerDifference) << description;
            EXPECT_LE(difference.differingPixelCount * 100, difference.comparedPixelCount * maximumDifferingPixelPercentage) << description;
        }

        bool matchesReference(const RegionDifference& difference) const
        {
            if (!difference.comparedPixelCount)
                return false;
            if (!m_usesAcceleratedDrawing)
                return !difference.differingPixelCount;
            return difference.largestDifference <= maximumRasterizerDifference && difference.differingPixelCount * 100 <= difference.comparedPixelCount * maximumDifferingPixelPercentage;
        }

        enum class IsReference : bool { No, Yes };
        static RetainPtr<WKWebViewConfiguration> configuration(const PageOptions& options, IsReference isReference)
        {
            RetainPtr<WKWebViewConfiguration> configuration;
            if (options.withInternals)
                configuration = configurationWithInternals();
            if (isReference == IsReference::No && options.findOverlayInUIProcess) {
                if (!configuration)
                    configuration = adoptNS([WKWebViewConfiguration new]);
                setFindOverlayInUIProcessEnabled(configuration, *options.findOverlayInUIProcess);
            }
#if ENABLE(UNIFIED_PDF)
            if (options.unifiedPDF) {
                configuration = configurationForWebViewTestingUnifiedPDF();
                if (isReference == IsReference::No && options.findOverlayInUIProcess)
                    setFindOverlayInUIProcessEnabled(configuration, *options.findOverlayInUIProcess);
            }
#endif
            configuration = configurationForLayerTreeComposite(WTF::move(configuration));
            if (isReference == IsReference::Yes)
                setFeatureEnabled(configuration, @"FindOverlayInUIProcessEnabled", false);
            if (!options.acceleratedDrawing)
                [[configuration preferences] _setAcceleratedDrawingEnabled:NO];
            if (!options.siteIsolationSharedProcess)
                setFeatureEnabled(configuration, @"SiteIsolationSharedProcessEnabled", false);
            if (options.mobileContentMode)
                [[configuration defaultWebpagePreferences] setPreferredContentMode:WKContentModeMobile];
            return configuration;
        }

        void prepare(const PageOptions& options)
        {
            for (TestWKWebView *webView : { referenceWebView(), testedWebView() }) {
                if (options.deviceScale)
                    [webView _setOverrideDeviceScaleFactor:options.deviceScale];
                if (options.editable)
                    [webView _setEditable:YES];
                [webView waitForNextPresentationUpdate];
                EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"innerWidth"] intValue], 800) << "the samples assume that a CSS pixel is a point";
            }
#if HAVE(UIFINDINTERACTION)
            m_referenceFind.emplace(referenceWebView());
            m_testedFind.emplace(testedWebView());
#endif
        }

        FindTestPage m_reference;
        FindTestPage m_tested;
        const bool m_usesAcceleratedDrawing;
#if HAVE(UIFINDINTERACTION)
        std::optional<FindInteractionTester> m_referenceFind;
        std::optional<FindInteractionTester> m_testedFind;
#endif
        std::optional<LayerTreeComposite> m_testedBefore;
        std::optional<LayerTreeComposite> m_referenceBefore;
    };

    void checkSubpixelChildFrameHolesAreOnTheChildFrameText(CGFloat deviceScale, bool isNested);
    void checkHolesFollowUIProcessScroll(const FrameSpec&, NOESCAPE const Function<void(TestWKWebView *)>& scroll, CGSize expectedOffset);
    void checkDocumentOverlay(DocumentOverlayInstallOrder);
    static HTTPServer::ResponseMap pageWithCrossSiteChildFrameResources(Vector<std::pair<String, String>>&& otherPathsAndMarkup = { });

#if HAVE(UIFINDINTERACTION)
    class OverlayPage {
        WTF_MAKE_NONCOPYABLE(OverlayPage);
    public:
        OverlayPage(const FrameSpec& root, SiteIsolation siteIsolation, RetainPtr<WKWebViewConfiguration> configuration = nil, HTTPServer::ResponseMap&& resources = { })
            : m_page { root, siteIsolation, configurationForLayerTreeComposite(configurationWithFindOverlayInUIProcess(WTF::move(configuration))), WTF::move(resources) }
            , m_find { m_page.webView() }
        {
        }

        TestWKWebView *webView() const { return m_page.webView(); }
        FindInteractionTester& find() { return m_find; }

        void beginFindSessionAndDecorateEveryMatch(NSString *query, NSUInteger expectedMatchCount)
        {
            m_find.didBeginTextSearchOperation();
            EXPECT_EQ([decorateEveryMatch(m_find, query) count], expectedMatchCount);
        }

        void beginFindSessionAndHighlightMatch(NSString *query, NSUInteger expectedMatchCount, NSUInteger highlightedMatchIndex)
        {
            m_find.didBeginTextSearchOperation();
            auto ranges { decorateEveryMatch(m_find, query) };
            EXPECT_EQ([ranges count], expectedMatchCount);
            if (highlightedMatchIndex < [ranges count])
                m_find.decorateFoundTextRange([ranges objectAtIndex:highlightedMatchIndex], UITextSearchFoundTextStyleHighlighted);
        }

    private:
        FindTestPage m_page;
        FindInteractionTester m_find;
    };
#endif

    static bool isFramedByLayerForFindOverlay(const FindOverlayLayerState& layer)
    {
        return layer.isInLayerForFindOverlay && layer.containerViewIsLastSubviewOfLayerForFindOverlay && CGRectEqualToRect(layer.containerViewFrameInLayerForFindOverlay, layer.layerForFindOverlayBounds);
    }

    static bool waitForFindOverlayContainer(TestWKWebView *webView)
    {
        return waitForFindOverlayLayer(webView, [](auto&) {
            return true;
        });
    }

    static Vector<RetainPtr<UIView>> findOverlaysOutsideContentView(TestWKWebView *webView)
    {
        Vector<RetainPtr<UIView>> views;
        for (UIView *view in webView.scrollView.subviews) {
            CGFloat red { 0 };
            CGFloat alpha { 0 };
            if (view == webView.textInputContentView || ![view.backgroundColor getRed:&red green:nil blue:nil alpha:&alpha])
                continue;
            if (std::abs(red * 255 - 26) < 0.5 && std::abs(alpha * 255 - 64) < 0.5)
                views.append(view);
        }
        return views;
    }

    static FrameSpec pageWithMatchEvery100Points(unsigned matchCount)
    {
        StringBuilder body;
        body.append(FindTestFixtures::matchStyle, "<div style='height: "_s, matchCount * 100 + 200, "px'></div>"_s);
        for (unsigned i = 0; i < matchCount; ++i)
            body.append("<p style='left: 20px; top: "_s, topOfMatchEvery100Points(i), "px'>hello</p>"_s);
        return FindTestFixtures::singleFrame(body.toString());
    }

    static CGFloat topOfMatchEvery100Points(unsigned index)
    {
        return 40 + 100 * index;
    }

    static Vector<CGRect> sortedHoleRects(TestWKWebView *webView)
    {
        Vector<CGRect> rects;
        for (NSValue *value in [webView _findOverlayHoleRectsForTesting])
            rects.append(value.CGRectValue);
        sortRectsByOrigin(rects);
        return rects;
    }

    static bool hasHoleAt(TestWKWebView *webView, CGPoint pointInDocument)
    {
        return std::ranges::any_of(sortedHoleRects(webView), [&](auto& rect) {
            return CGRectContainsPoint(rect, pointInDocument);
        });
    }

    static bool areMovedBy(const Vector<CGRect>& rects, const Vector<CGRect>& rectsBefore, CGSize offset)
    {
        if (rects.isEmpty() || rects.size() != rectsBefore.size())
            return false;
        for (size_t i = 0; i < rects.size(); ++i) {
            if (std::abs(CGRectGetMinX(rects[i]) - (CGRectGetMinX(rectsBefore[i]) + offset.width)) > 1 || std::abs(CGRectGetMinY(rects[i]) - (CGRectGetMinY(rectsBefore[i]) + offset.height)) > 1)
                return false;
        }
        return true;
    }

    static UIScrollView *childScrollViewWithContentHeight(UIView *view, CGFloat minimumContentHeight)
    {
        for (UIView *subview in view.subviews) {
            if (auto *scrollView = dynamic_objc_cast<UIScrollView>(subview); scrollView && [subview isKindOfClass:NSClassFromString(@"WKChildScrollView")] && scrollView.contentSize.height >= minimumContentHeight)
                return scrollView;
            if (auto *scrollView = childScrollViewWithContentHeight(subview, minimumContentHeight))
                return scrollView;
        }
        return nil;
    }

    static void postApplicationBackgroundNotifications(TestWKWebView *webView)
    {
        [NSNotificationCenter.defaultCenter postNotificationName:UIApplicationDidEnterBackgroundNotification object:UIApplication.sharedApplication userInfo:@{ @"isSuspendedUnderLock": @NO }];
        [NSNotificationCenter.defaultCenter postNotificationName:UISceneDidEnterBackgroundNotification object:[webView window].windowScene];
    }

    static void postApplicationForegroundNotifications(TestWKWebView *webView)
    {
        [NSNotificationCenter.defaultCenter postNotificationName:UIApplicationWillEnterForegroundNotification object:UIApplication.sharedApplication userInfo:@{ @"isSuspendedUnderLock": @NO }];
        [NSNotificationCenter.defaultCenter postNotificationName:UISceneWillEnterForegroundNotification object:[webView window].windowScene];
    }

    static void zoomAtTopLeft(TestWKWebView *webView, CGFloat zoomScale)
    {
        // A layer tree commit that the web process sends before it gets the new zoom scale would reset that zoom scale.
        [webView waitForNextPresentationUpdate];
        [[webView scrollView] setZoomScale:zoomScale animated:NO];
        [[webView scrollView] setContentOffset:CGPointZero animated:NO];
        EXPECT_TRUE(Util::waitFor([&] {
            return [[webView objectByEvaluatingJavaScript:@"visualViewport.scale"] doubleValue] == zoomScale && ![[webView objectByEvaluatingJavaScript:@"visualViewport.pageTop"] doubleValue];
        }));
        [webView waitForNextPresentationUpdate];
    }

#if HAVE(UIFINDINTERACTION)
    static Vector<Sample> holesAtTopOfTallPage(const PagePair& pages)
    {
        return {
            pages.hole("main frame match at y = 40"_s, { }, @"hello", 0),
            pages.hole("main frame match at y = 400"_s, { }, @"hello", 1),
            pages.hole("child frame match"_s, { 0 }, @"hello", 0),
            background("main frame"_s, mainDimPoint),
        };
    }

    static Vector<FindOverlayTileSurface> tileSurfacesAfterFindInTallPage(PagePair& pages, SiteIsolation siteIsolation)
    {
        pages.expectFramesHaveOwnProcessWithSiteIsolation(siteIsolation, { { 0 } });
        pages.beginFindSessionAndDecorateEveryMatch(@"hello", 5);
        pages.expectMatchesReference(holesAtTopOfTallPage(pages));
        return findOverlayTileSurfaces(pages.testedWebView());
    }

    static Vector<RetainPtr<IOSurfaceRef>> surfacesOutsideLayerTree(TestWKWebView *webView, const Vector<FindOverlayTileSurface>& tileSurfaces)
    {
        auto shownSurfaces { paintedTileSurfaces(webView) };
        Vector<RetainPtr<IOSurfaceRef>> surfaces;
        for (auto& tileSurface : tileSurfaces) {
            if (!shownSurfaces.contains(tileSurface.surface))
                surfaces.append(tileSurface.surface);
        }
        return surfaces;
    }
#endif

};

#if HAVE(UIFINDINTERACTION)
INSTANTIATE_TEST_SUITE_P(FindInPage, FindInteractionOverlay, testing::Values(SiteIsolation::Off, SiteIsolation::On), [](auto& info) {
    return std::string { info.param == SiteIsolation::On ? "SiteIsolation" : "NoSiteIsolation" };
});

// Without site isolation, only AlwaysUseFindOverlayInUIProcess turns on the UI process overlay, so a second run would check the
// same code.
class FindInteractionOverlayWithSiteIsolation : public FindInteractionOverlay { };

INSTANTIATE_TEST_SUITE_P(FindInPage, FindInteractionOverlayWithSiteIsolation, testing::Values(SiteIsolation::On), [](auto&) {
    return std::string { "SiteIsolation" };
});

TEST_P(FindInteractionOverlay, CrossSiteFrameMatchesHaveHoles)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("nothing"_s, "hello"_s), GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 2);

    pages.expectMatchesReference({
        pages.hole("first child frame match"_s, { 0 }, @"hello", 0),
        pages.hole("second child frame match"_s, { 0 }, @"hello", 1),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

TEST_P(FindInteractionOverlay, NestedFramesHaveNoStrayHole)
{
    // The grandchild frame has the main frame's site, so with site isolation its match is in the main frame's process, inside a frame of another process.
    FrameSpec root {
        .body = makeString(FindTestFixtures::matchStyle, "<p style='left: 600px; top: 20px'>hello</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>hello</p>"_s),
            .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s,
            .children = { {
                .body = makeString(FindTestFixtures::matchStyle, "<p style='left: 120px; top: 60px'>hello</p>"_s),
                .iframeAttributes = "style='position: absolute; left: 60px; top: 80px; width: 280px; height: 180px; border: none'"_s,
            } },
        } },
    };
    PagePair pages { root, GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    EXPECT_EQ(processIdentifier(pages.testedWebView(), { 0, 0 }), processIdentifier(pages.testedWebView(), { }));
    CGPoint grandchildMatchCenterInGrandchildFrame { textCenterInFrame(pages.referenceWebView(), { 0, 0 }, @"p") };
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 3);

    pages.expectMatchesReference({
        pages.hole("main frame match"_s, { }, @"hello"),
        pages.hole("child frame match"_s, { 0 }, @"hello"),
        pages.hole("grandchild frame match"_s, { 0, 0 }, @"hello"),
        background("main frame at the grandchild frame match's place in the grandchild frame"_s, grandchildMatchCenterInGrandchildFrame),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

TEST_P(FindInteractionOverlay, ScrolledCrossSiteFrameHolesFollow)
{
    auto root { FindTestFixtures::mainAndChildFrame("nothing"_s, "nothing"_s) };
    root.children[0].body = makeString(FindTestFixtures::matchStyle, "<style>body { height: 2000px }</style><p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 300px'>hello again</p>"_s);
    PagePair pages { root, GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    CGRect firstChildFrameMatchBeforeScrolling { matchRect(pages.referenceWebView(), { 0 }, @"hello", 0) };
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 2);

    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester&) {
        [webView objectByEvaluatingJavaScript:@"scrollTo(0, 250); true" inFrame:frameInfo(webView, { 0 })];
        [webView waitForNextPresentationUpdate];
    });

    pages.expectMatchesReference({
        pages.hole("child frame match scrolled into view"_s, { 0 }, @"hello", 1),
        background("child frame where its first match was before scrolling"_s, CGPointMake(CGRectGetMidX(firstChildFrameMatchBeforeScrolling), CGRectGetMidY(firstChildFrameMatchBeforeScrolling))),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

TEST_P(FindInteractionOverlayWithSiteIsolation, SharedProcessRootsHaveHoles)
{
    auto childFrame { [](ASCIILiteral left) {
        return FrameSpec {
            .host = "b.com"_s,
            .body = makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>hello</p>"_s),
            .iframeAttributes = makeString("style='position: absolute; left: "_s, left, "; top: 150px; width: 300px; height: 200px; border: none'"_s),
        };
    } };
    FrameSpec root {
        .body = makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>nothing</p>"_s),
        .children = { childFrame("100px"_s), childFrame("450px"_s) },
    };
    PagePair pages { root, GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 }, { 1 } });
    EXPECT_EQ(processIdentifier(pages.testedWebView(), { 0 }), processIdentifier(pages.testedWebView(), { 1 }));
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 2);

    pages.expectMatchesReference({
        pages.hole("first child frame match"_s, { 0 }, @"hello"),
        pages.hole("second child frame match"_s, { 1 }, @"hello"),
        background("main frame"_s, mainDimPoint),
        background("first child frame"_s, CGPointMake(300, 300)),
        background("second child frame"_s, CGPointMake(650, 300)),
    });
}

TEST_P(FindInteractionOverlay, HolesAlignInRightToLeftAndVerticalRoots)
{
    // The child frame's document fits the child frame because the composite draws no text in a frame whose document overflows
    // along the inline axis.
    for (auto [documentStyle, mainBodySize, childBodySize] : { std::tuple { "direction: rtl"_s, "width: 1200px"_s, "width: 400px"_s }, { "writing-mode: vertical-lr; direction: rtl"_s, "width: 1200px; height: 1200px"_s, "width: 400px; height: 300px"_s } }) {
        SCOPED_TRACE(documentStyle.characters());
        auto body { [documentStyle](ASCIILiteral bodySize) {
            return makeString("<meta name='viewport' content='width=device-width, initial-scale=1'><style>html { "_s, documentStyle, " } body { margin: 0; "_s, bodySize, "; background: white } p { margin: 20px; font: 16px/20px monospace }</style><p>hello</p><p>hello</p>"_s);
        } };
        FrameSpec root {
            .body = body(mainBodySize),
            .children = { { .host = "b.com"_s, .body = body(childBodySize), .iframeAttributes = "style='width: 400px; height: 300px; border: none'"_s } },
        };
        // On iPad, the desktop content mode would widen the layout viewport to the main frame's overflowing document.
        PagePair pages { root, GetParam(), { .mobileContentMode = true } };
        pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
        pages.beginFindSessionAndDecorateEveryMatch(@"hello", 4);

        pages.expectMatchesReference({
            pages.hole("first main frame match"_s, { }, @"hello", 0),
            pages.hole("second main frame match"_s, { }, @"hello", 1),
            pages.hole("first child frame match"_s, { 0 }, @"hello", 0),
            pages.hole("second child frame match"_s, { 0 }, @"hello", 1),
        });
    }
}

void FindInteractionOverlay::checkSubpixelChildFrameHolesAreOnTheChildFrameText(CGFloat deviceScale, bool isNested)
{
    // Put the grandchild frame in a third process so that its holes are placed through two remote frames.
    PagePair pages { "/main"_s, htmlResources(FindTestFixtures::subpixelChildFramePages(isNested)), GetParam(), { .deviceScale = deviceScale, .siteIsolationSharedProcess = !isNested } };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    if (isNested) {
        pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0, 0 } });
        EXPECT_EQ(processIdentifier(pages.testedWebView(), { 0, 0 }) != processIdentifier(pages.testedWebView(), { 0 }), GetParam() == SiteIsolation::On);
    }
    Vector<unsigned> matchFramePath { isNested ? Vector<unsigned> { 0, 0 } : Vector<unsigned> { 0 } };
    pages.captureBeforeFind();
    pages.beginFindSessionAndDecorateEveryMatch(@"build", isNested ? 3 : 6);

    CGRect childContentBoxInView { CGRectIntersection(FindTestFixtures::subpixelChildFrameContentBox, [pages.referenceWebView() bounds]) };
    Vector<Sample> samples {
        pages.hole("first match in the frame"_s, matchFramePath, @"build", 0),
        pages.hole("second match in the frame"_s, matchFramePath, @"build", 1),
        background("child frame"_s, FindTestFixtures::subpixelChildFrameBackgroundPoint),
        background("main frame"_s, FindTestFixtures::subpixelMainFrameBackgroundPoint),
    };
    if (GetParam() == SiteIsolation::Off) {
        pages.expectRegionMatchesReference(childContentBoxInView, 2, samples);
        return;
    }

    // A frame in another process has its layers, and so its text, at its content box origin snapped to device pixels, not at
    // whole points.
    auto snappedFrameOffset { [deviceScale](CGPoint contentOrigin) {
        auto offset { [deviceScale](CGFloat value) {
            return std::round(value * deviceScale) / deviceScale - std::round(value);
        } };
        return CGSizeMake(offset(contentOrigin.x), offset(contentOrigin.y));
    } };
    CGSize offset { snappedFrameOffset(FindTestFixtures::subpixelChildFrameContentBox.origin) };
    if (isNested) {
        // In the child frame, layout puts the grandchild frame's content box (33.6, 43.2) at (34, 43).
        CGSize grandchildOffset { snappedFrameOffset(CGPointMake(33.6, 43.2)) };
        offset = CGSizeMake(offset.width + grandchildOffset.width, offset.height + grandchildOffset.height);
    }

    PagePair withoutSiteIsolation { "/main"_s, htmlResources(FindTestFixtures::subpixelChildFramePages(isNested)), SiteIsolation::Off, { .deviceScale = deviceScale } };
    withoutSiteIsolation.beginFindSessionAndDecorateEveryMatch(@"build", isNested ? 3 : 6);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(withoutSiteIsolation.testedWebView()));
    [withoutSiteIsolation.testedWebView() waitForNextPresentationUpdate];
    auto expectedHoleRects { sortedHoleRects(withoutSiteIsolation.testedWebView()) };
    ASSERT_FALSE(expectedHoleRects.isEmpty());
    for (auto& rect : expectedHoleRects) {
        if (CGRectContainsRect(CGRectInset(FindTestFixtures::subpixelChildFrameContentBox, -1, -1), rect))
            rect = CGRectOffset(rect, offset.width, offset.height);
    }
    sortRectsByOrigin(expectedHoleRects);

    auto areNearlyEqual { [](CGRect a, CGRect b) {
        return std::abs(a.origin.x - b.origin.x) < 0.01 && std::abs(a.origin.y - b.origin.y) < 0.01 && std::abs(a.size.width - b.size.width) < 0.01 && std::abs(a.size.height - b.size.height) < 0.01;
    } };
    auto description { [](const Vector<CGRect>& rects) {
        StringBuilder builder;
        for (auto& rect : rects)
            builder.append('(', rect.origin.x, ", "_s, rect.origin.y, ", "_s, rect.size.width, ", "_s, rect.size.height, ") "_s);
        return builder.toString();
    } };
    EXPECT_TRUE(Util::waitFor([&] {
        return std::ranges::equal(sortedHoleRects(pages.testedWebView()), expectedHoleRects, areNearlyEqual);
    })) << "holes " << description(sortedHoleRects(pages.testedWebView())) << "where " << description(expectedHoleRects) << "was expected";
    EXPECT_TRUE(expectShowsHolesAndBackground(pages.testedWebView(), samples, "the view with site isolation"_s));
}

TEST_P(FindInteractionOverlay, SubpixelChildFrameHolesAreOnTheChildFrameTextAtDeviceScale3)
{
    checkSubpixelChildFrameHolesAreOnTheChildFrameText(3, false);
}

TEST_P(FindInteractionOverlay, SubpixelChildFrameHolesAreOnTheChildFrameTextForNestedFrameAtDeviceScale3)
{
    checkSubpixelChildFrameHolesAreOnTheChildFrameText(3, true);
}

TEST_P(FindInteractionOverlayWithSiteIsolation, HolesAcrossTileSeamsMatchWebProcessPainterAtDeviceScale3)
{
    StringBuilder body;
    body.append(FindTestFixtures::matchStyle, "<style>body { height: 3000px } p { font: 16px/20px Menlo }</style>"_s);
    for (int y : { 128, 256, 384, 512 }) {
        for (int x : { 128, 256, 384, 512 })
            body.append("<p style='left: "_s, x - 24, "px; top: "_s, y - 10, "px'>hello</p>"_s);
    }
    FrameSpec root {
        .body = makeString(FindTestFixtures::matchStyle, "<style>body { height: 3000px }</style>"_s),
        .children = { { .host = "b.com"_s, .body = body.toString(), .iframeAttributes = "style='position: absolute; left: 0; top: 0; width: 800px; height: 600px; border: none'"_s } },
    };
    PagePair pages { root, GetParam(), { .deviceScale = 3 } };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.captureBeforeFind();
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 16);

    pages.expectRegionMatchesReference(CGRectMake(96, 110, 456, 424), 1, {
        pages.hole("match across no seam"_s, { 0 }, @"hello", 0),
        pages.hole("match across the vertical seam"_s, { 0 }, @"hello", 3),
        pages.hole("match across both seams"_s, { 0 }, @"hello", 15),
        background("child frame"_s, CGPointMake(60, 60)),
    });
}

TEST_P(FindInteractionOverlayWithSiteIsolation, UncompositedChildFrameMatchDimsPage)
{
    for (auto iframeAttributes : { "width='0' height='0' style='border: none'"_s, "style='visibility: hidden; position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'"_s }) {
        SCOPED_TRACE(iframeAttributes.characters());
        auto root { FindTestFixtures::mainAndChildFrame("nothing"_s, "hello"_s) };
        root.children[0].iframeAttributes = iframeAttributes;
        PagePair pages { root, GetParam(), { .findOverlayInUIProcess = std::nullopt } };
        pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
        pages.beginFindSessionAndDecorateEveryMatch(@"hello", 2);

        pages.expectMatchesReference({
            background("main frame"_s, mainDimPoint),
            background("where the child frame would be"_s, childDimPoint),
        });
    }
}

TEST_P(FindInteractionOverlay, ReplaceInCrossSiteFrameUpdatesHoles)
{
    auto root { FindTestFixtures::mainAndChildFrame("nothing"_s, "nothing"_s) };
    root.children[0].body = makeString(FindTestFixtures::matchStyle, "<div contenteditable><p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 60px'>hello</p><p style='left: 20px; top: 100px'>hello</p></div>"_s);
    PagePair pages { root, GetParam(), { .editable = true } };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    CGRect replacedMatchRect { matchRect(pages.referenceWebView(), { 0 }, @"hello", 0) };
    pages.forEachWebView([](TestWKWebView *, FindInteractionTester& find) {
        find.didBeginTextSearchOperation();
        auto ranges { decorateEveryMatch(find, @"hello") };
        ASSERT_EQ([ranges count], 3u);
        find.replaceFoundTextInRange([ranges firstObject], @"howdy");
        EXPECT_EQ([clearAndDecorateEveryMatch(find, @"hello") count], 2u);
    });

    pages.expectMatchesReference({
        pages.hole("first child frame match left after replacing one"_s, { 0 }, @"hello", 0),
        pages.hole("second child frame match left after replacing one"_s, { 0 }, @"hello", 1),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });

    pages.forEachWebView([](TestWKWebView *, FindInteractionTester& find) {
        auto remainingRanges { find.performTextSearch(@"hello") };
        for (UITextRange *range in remainingRanges.get())
            find.replaceFoundTextInRange(range, @"howdy");
        EXPECT_EQ([clearAndDecorateEveryMatch(find, @"hello") count], 0u);
    });

    pages.expectMatchesReference({
        background("where the replaced match was"_s, CGPointMake(CGRectGetMidX(replacedMatchRect), CGRectGetMidY(replacedMatchRect))),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

TEST_P(FindInteractionOverlayWithSiteIsolation, FindSessionBegunDuringFadeOutUpdatesHoles)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("nothing"_s, "hello world"_s), GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 2);

    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester& find) {
        find.didEndTextSearchOperation(WaitForFindOverlayRemoval::No);
        pauseFindOverlayFade([webView _layerForFindOverlay]);
        find.didBeginTextSearchOperation();
        EXPECT_TRUE([webView _layerForFindOverlay]);
        EXPECT_EQ([clearAndDecorateEveryMatch(find, @"world") count], 2u);
        resumeFindOverlayFade([webView _layerForFindOverlay]);
    });

    pages.expectMatchesReference({
        pages.hole("first child frame match of the second search"_s, { 0 }, @"world", 0),
        pages.hole("second child frame match of the second search"_s, { 0 }, @"world", 1),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

TEST_P(FindInteractionOverlayWithSiteIsolation, ContainerIsInsideFindOverlayLayer)
{
    OverlayPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam() };
    RetainPtr webView { page.webView() };
    page.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    ASSERT_TRUE(waitForFindOverlayContainer(webView)) << "no find overlay container";
    ASSERT_TRUE(waitForFindOverlayLayer(webView, isFramedByLayerForFindOverlay));
    EXPECT_TRUE(findOverlayLayerStates(webView)[0].containerViewHidesAccessibilityElements);

    [webView setFrame:CGRectMake(0, 0, 700, 500)];
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(waitForFindOverlayLayer(webView, isFramedByLayerForFindOverlay)) << "after the web view's resize";

    [webView objectByEvaluatingJavaScript:@"document.body.style.height = '3600px'; true"];
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(waitForFindOverlayLayer(webView, isFramedByLayerForFindOverlay)) << "after the document grew";
}

TEST_P(FindInteractionOverlayWithSiteIsolation, ContainerHasNoAnimationOfItsOwn)
{
    OverlayPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam() };
    RetainPtr webView { page.webView() };
    size_t samplesWithContainer { 0 };
    auto expectNoAnimation { [webView, &samplesWithContainer] {
        for (auto& layer : findOverlayLayerStates(webView)) {
            ++samplesWithContainer;
            EXPECT_TRUE(layer.animationKeys.isEmpty()) << "the container has " << layer.animationKeys.size() << " animations";
        }
    } };

    [webView didBeginTextSearchOperation];
    EXPECT_EQ([decorateEveryMatch(page.find(), @"hello") count], 4u);
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        expectNoAnimation();
        RetainPtr layer { [webView _layerForFindOverlay] };
        return layer && [layer opacity] == 1 && ![layer animationForKey:@"findOverlayFadeIn"];
    }));
    page.find().didEndTextSearchOperation(WaitForFindOverlayRemoval::No);
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        expectNoAnimation();
        return ![webView _layerForFindOverlay];
    }));
    EXPECT_GT(samplesWithContainer, 0u) << "no find overlay container";
}

TEST_P(FindInteractionOverlayWithSiteIsolation, TapUnderOverlayReachesPage)
{
    static constexpr CGPoint linkPoint { 615, 310 };
    static constexpr CGPoint scrollerPoint { 640, 420 };
    auto root { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s) };
    root.body = makeString(root.body, "<a href='#tapped' style='position: absolute; left: 600px; top: 300px; font: 16px/20px monospace'>link</a>"
        "<div style='position: absolute; left: 540px; top: 360px; width: 200px; height: 120px; overflow: scroll'><div style='height: 800px; font: 16px/20px monospace'>hello</div></div>"_s);
    PagePair pages { root, GetParam() };
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 5);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(pages.referenceWebView()));
    EXPECT_TRUE(waitForFindOverlayToFadeIn(pages.testedWebView()));
    EXPECT_WK_STREQ(NSStringFromClass([pages.referenceWebView() hitTest:scrollerPoint withEvent:nil].class), @"WKChildScrollView");

    // TestWebKitAPI cannot send a tap on the simulator, so the test compares the view that a tap would reach.
    for (auto point : { linkPoint, scrollerPoint }) {
        SCOPED_TRACE(point);
        RetainPtr referenceHitView { [pages.referenceWebView() hitTest:point withEvent:nil] };
        RetainPtr testedHitView { [pages.testedWebView() hitTest:point withEvent:nil] };
        ASSERT_TRUE(referenceHitView);
        EXPECT_WK_STREQ(NSStringFromClass([referenceHitView class]), NSStringFromClass([testedHitView class]));
        EXPECT_EQ([testedHitView isDescendantOfView:pages.testedWebView().textInputContentView], [referenceHitView isDescendantOfView:pages.referenceWebView().textInputContentView]);
    }
}

TEST_P(FindInteractionOverlayWithSiteIsolation, WebProcessOverlayHasNoBackingStore)
{
    auto root { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s) };
    root.body = makeString(root.body, "<div style='position: absolute; top: 0; width: 1px; height: 3000px'></div>"_s);
    OverlayPage page { root, GetParam(), configurationWithInternals() };
    RetainPtr webView { page.webView() };
    page.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

    page.find().clearAllDecoratedFoundText();
    [webView objectByEvaluatingJavaScript:@"scrollTo(0, 200); true"];
    [webView waitForNextPresentationUpdate];
    [webView setFrame:CGRectMake(0, 0, 700, 500)];
    [webView waitForNextPresentationUpdate];
    ASSERT_TRUE([webView _layerForFindOverlay]);
    EXPECT_EQ(webProcessFindOverlayLayerCountWithContents(webView), 0u);
    RetainPtr<NSString> pageOverlayLayerTree { [webView objectByEvaluatingJavaScript:@"internals.pageOverlayLayerTreeAsText()"] };
    EXPECT_FALSE([pageOverlayLayerTree containsString:@"(drawsContent 1)"]) << [pageOverlayLayerTree UTF8String];
}

#if ENABLE(UNIFIED_PDF)

TEST_P(FindInteractionOverlayWithSiteIsolation, MainFramePDFReplacedDuringFindSessionLeavesNoWebProcessOverlayContent)
{
    auto resources { FindTestFixtures::pdfResources() };
    resources.add("/document"_s, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, makeString("<!DOCTYPE html>"_s, FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 60px'>hello</p>"_s) });
    PagePair pages { "/test.pdf"_s, resources, GetParam(), { .unifiedPDF = true } };
    pages.forEachWebView([](TestWKWebView *, FindInteractionTester& find) {
        find.didBeginTextSearchOperation();
        EXPECT_GT([decorateEveryMatch(find, @"555") count], 0u);
    });

    // The PDF plugin draws its own matches, so the web process overlay draws over the PDF in both web views.
    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester& find) {
        navigateMainFrame(webView, @"https://a.com/document");
        EXPECT_EQ([clearAndDecorateEveryMatch(find, @"hello") count], 2u);
    });
    pages.expectMatchesReference({
        pages.hole("first match"_s, { }, @"hello", 0),
        background("page"_s, mainDimPoint),
    });
    EXPECT_TRUE(webProcessFindOverlayIsTransparent(pages.testedWebView()));

    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester& find) {
        navigateMainFrame(webView, @"https://a.com/test.pdf");
        EXPECT_GT([clearAndDecorateEveryMatch(find, @"555") count], 0u);
    });
    pages.expectMatchesReference({
        background("PDF page"_s, CGPointMake(400, 450)),
    });
}

#endif // ENABLE(UNIFIED_PDF)

TEST_P(FindInteractionOverlayWithSiteIsolation, FirstFindFadesInTogether)
{
    OverlayPage page { FindTestFixtures::mainAndChildFrame("nothing"_s, "hello"_s), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    [webView didBeginTextSearchOperation];
    auto ranges { page.find().performTextSearch(@"hello") };
    ASSERT_EQ([ranges count], 2u);
    for (UITextRange *range in ranges.get())
        [webView decorateFoundTextRange:range inDocument:nil usingStyle:UITextSearchFoundTextStyleFound];

    RetainPtr<CAAnimation> layerAnimation;
    EXPECT_TRUE(Util::waitFor([&] {
        layerAnimation = [[webView _layerForFindOverlay] animationForKey:@"findOverlayFadeIn"];
        return !!layerAnimation;
    })) << "the find overlay never faded in";
    Vector<Sample> samples {
        { "first child frame match"_s, CGRectInset(matchRect(webView, { 0 }, @"hello", 0), 1, 1), SampleKind::Hole },
        background("main frame"_s, mainDimPoint),
    };
    EXPECT_TRUE(showsHolesAndBackground(webView, samples)) << "the first composite with the find overlay shown has no holes";
    auto outsideViews { findOverlaysOutsideContentView(webView) };
    EXPECT_EQ(outsideViews.size(), 4u);
    for (auto& view : outsideViews) {
        RetainPtr viewAnimation { [[view layer] animationForKey:@"findOverlayFadeIn"] };
        ASSERT_TRUE(viewAnimation);
        EXPECT_EQ([viewAnimation beginTime], [layerAnimation beginTime]);
    }

    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    EXPECT_TRUE(findOverlayStatistics(webView).visibleTilesWerePaintedAtFadeIn);
}

TEST_P(FindInteractionOverlayWithSiteIsolation, HideDropsPendingPaints)
{
    OverlayPage page { FindTestFixtures::singleFrame(FindTestFixtures::gridPageMarkup({ { .columns = 6, .rows = 6, .cellSize = { 120, 90 }, .font = "16px Menlo"_s } })), GetParam() };
    RetainPtr webView { page.webView() };
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];

    [webView _setFindOverlayHoldsTilePaintsForTesting:YES];
    page.find().didBeginTextSearchOperation();
    EXPECT_EQ([decorateEveryMatchBeforeOneUpdate(webView, page.find(), @"q") count], 36u);
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView _findOverlayHoleRectsForTesting].count > 0;
    }));
    auto surfacesBeforeHiding { paintedTileSurfaces(webView) };
    page.find().didEndTextSearchOperation(WaitForFindOverlayRemoval::No);
    pauseFindOverlayFade([webView _layerForFindOverlay]);
    [webView _setFindOverlayHoldsTilePaintsForTesting:NO];
    [webView waitForNextPresentationUpdate];

    findOverlayStatistics(webView);
    EXPECT_EQ(paintedTileSurfaces(webView), surfacesBeforeHiding);
    resumeFindOverlayFade([webView _layerForFindOverlay]);
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _layerForFindOverlay];
    }));
    auto statistics { waitForFindOverlayStatistics(webView, [](auto& statistics) {
        return !statistics.tileLayers;
    }) };
    EXPECT_GT(statistics.paintCount, 0u);
}

TEST_P(FindInteractionOverlayWithSiteIsolation, UnchangedCommitsSkipUpdates)
{
    OverlayPage page { FindTestFixtures::pulsingGridInMainAndChildFrame({ .origin = { 20, 20 }, .columns = 6, .rows = 6, .columnStep = 1, .rowStep = 1 }), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    constexpr uint64_t rootCount { 2 };

    page.find().didBeginTextSearchOperation();
    EXPECT_EQ([decorateEveryMatchBeforeOneUpdate(webView, page.find(), @"q") count], 72u);
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
    [webView waitForNextPresentationUpdate];
    auto before { findOverlayStatistics(webView) };

    for (auto& path : { Vector<unsigned> { }, Vector<unsigned> { 0 } })
        [webView objectByEvaluatingJavaScript:@"document.getElementById('pulse').className = 'pulsing'; true" inFrame:frameInfo(webView, path)];
    for (unsigned i = 0; i < 20; ++i)
        [webView waitForNextPresentationUpdate];

    auto after { findOverlayStatistics(webView) };
    uint64_t updateCount { after.updatesUnderLock() - before.updatesUnderLock() };
    ASSERT_GT(updateCount, 0u);
    EXPECT_GE(after.skippedUpdates - before.skippedUpdates, 10u);
    EXPECT_EQ(after.mappingPasses, before.mappingPasses);
    EXPECT_EQ(after.paintCount, before.paintCount);
    EXPECT_GT(after.layerQueriesUnderLock - before.layerQueriesUnderLock, 0u);
    EXPECT_LE(after.layerQueriesUnderLock - before.layerQueriesUnderLock, updateCount * rootCount * FindTestFixtures::maximumLayerQueriesPerRootUnderLock);
}

TEST_P(FindInteractionOverlayWithSiteIsolation, SubframeProvisionalLoadKeepsFindSessionOverlay)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "hello world"_s), GetParam(), { }, htmlResources({ { "/next"_s, makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>next</p>"_s) } }) };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    CGRect mainFrameMatchRect { matchRect(pages.referenceWebView(), { }, @"hello", 0) };
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 4);

    std::array<BlockPtr<void(WKNavigationResponsePolicy)>, 2> heldResponses;
    std::array<RetainPtr<TestNavigationDelegate>, 2> navigationDelegates;
    size_t webViewIndex { 0 };
    pages.forEachWebView([&](TestWKWebView *webView, FindInteractionTester& find) {
        auto& heldResponse { heldResponses[webViewIndex] };
        navigationDelegates[webViewIndex] = navigationDelegateAllowingAnyCertificate(webView);
        [navigationDelegates[webViewIndex] setDecidePolicyForNavigationResponse:makeBlockPtr([&heldResponse](WKNavigationResponse *response, void (^decisionHandler)(WKNavigationResponsePolicy)) {
            if (response.isForMainFrame) {
                decisionHandler(WKNavigationResponsePolicyAllow);
                return;
            }
            heldResponse = makeBlockPtr(decisionHandler);
        }).get()];
        [webView objectByEvaluatingJavaScript:@"document.body.appendChild(Object.assign(document.createElement('iframe'), { src: 'https://c.com/next', style: 'position: absolute; left: 600px; top: 400px; width: 150px; height: 100px; border: none' })); true"];
        EXPECT_TRUE(Util::waitFor([&] {
            return !!heldResponse;
        }));
        EXPECT_EQ([clearAndDecorateEveryMatch(find, @"world") count], 2u);
        ++webViewIndex;
    });

    EXPECT_FALSE(findOverlayLayerStates(pages.testedWebView()).isEmpty()) << "no find overlay container during the child frame's provisional load";
    pages.expectMatchesReference({
        pages.hole("first child frame match decorated during the provisional load"_s, { 0 }, @"world", 0),
        background("main frame where its match was"_s, CGPointMake(CGRectGetMidX(mainFrameMatchRect), CGRectGetMidY(mainFrameMatchRect))),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
    for (auto& heldResponse : heldResponses) {
        if (heldResponse)
            heldResponse(WKNavigationResponsePolicyAllow);
    }
}

HTTPServer::ResponseMap FindInteractionOverlay::pageWithCrossSiteChildFrameResources(Vector<std::pair<String, String>>&& otherPathsAndMarkup)
{
    Vector<std::pair<String, String>> pathsAndMarkup {
        { "/next"_s, makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>next</p>"
            "<iframe src='https://d.com/next_child' style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'></iframe>"_s) },
        { "/next_child"_s, makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 60px'>hello</p>"_s) },
    };
    pathsAndMarkup.appendVector(WTF::move(otherPathsAndMarkup));
    return htmlResources(WTF::move(pathsAndMarkup));
}

TEST_P(FindInteractionOverlayWithSiteIsolation, OverlayStaysUntilProcessSwapCommits)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), { }, pageWithCrossSiteChildFrameResources() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    Vector<Sample> samples {
        pages.hole("first main frame match"_s, { }, @"hello", 0),
        pages.hole("first child frame match"_s, { 0 }, @"hello", 0),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    };
    pages.expectMatchesReference(samples);

    std::optional<HeldNavigationResponse> referenceNavigation;
    std::optional<HeldNavigationResponse> testedNavigation;
    referenceNavigation.emplace(pages.referenceWebView(), @"https://c.com/next");
    testedNavigation.emplace(pages.testedWebView(), @"https://c.com/next");
    pages.expectMatchesReference(samples);

    // Neither web view has a layer for the find overlay until the new page's first layer tree commit, so the samples compare
    // composites.
    auto referenceBeforeCommit { compositeLayerTree(pages.referenceWebView()) };
    std::optional<LayerTreeComposite> referenceAfterCommit;
    pages.forEachWebView([&](TestWKWebView *webView, FindInteractionTester&) {
        bool isReference { webView == pages.referenceWebView() };
        auto& navigation { isReference ? *referenceNavigation : *testedNavigation };
        navigation.allowAndStopNewProcessAtCommit();
        auto& expected { isReference ? referenceBeforeCommit : *referenceAfterCommit };
        waitUntil(MonotonicTime::now() + matchTimeout, [&] {
            auto composite { compositeLayerTree(webView) };
            return std::ranges::all_of(samples, [&](auto& sample) {
                return largestChannelDifference(composite.meanColorInRect(sample.rect), expected.meanColorInRect(sample.rect)) <= tolerance(sample);
            });
        });
        auto composite { compositeLayerTree(webView) };
        for (auto& sample : samples) {
            auto color { composite.meanColorInRect(sample.rect) };
            auto expectedSampleColor { expected.meanColorInRect(sample.rect) };
            EXPECT_LE(largestChannelDifference(color, expectedSampleColor), tolerance(sample)) << (isReference ? "the reference" : "the tested web view") << " after the commit, " << sample.description << " at " << sample.rect << ": " << colorDescription(color) << ", expected " << colorDescription(expectedSampleColor);
        }
        if (isReference)
            referenceAfterCommit = WTF::move(composite);
        navigation.resumeNewProcess();
    });

    [pages.testedWebView() waitForNextPresentationUpdate];
    EXPECT_TRUE(findOverlayLayerStates(pages.testedWebView()).isEmpty());
    EXPECT_FALSE([pages.testedWebView() _layerForFindOverlay]);
}

TEST_P(FindInteractionOverlayWithSiteIsolation, MainFrameNavigationDuringFindSession)
{
    auto resources { pageWithCrossSiteChildFrameResources({
        { "/same"_s, makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>hello</p>"
            "<iframe src='https://b.com/same_child' style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none'></iframe>"_s) },
        { "/same_child"_s, makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 60px'>hello</p>"_s) },
    }) };
    PagePair pages { FindTestFixtures::mainAndChildFrame("nothing"_s, "hello"_s), GetParam(), { }, resources };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 2);
    pages.expectMatchesReference({
        pages.hole("first child frame match"_s, { 0 }, @"hello", 0),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });

    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester& find) {
        pid_t previousMainFrameProcessIdentifier { processIdentifier(webView, { }) };
        navigateMainFrame(webView, @"https://a.com/same");
        [webView waitForNextPresentationUpdate];
        EXPECT_EQ(processIdentifier(webView, { }), previousMainFrameProcessIdentifier);
        EXPECT_EQ([clearAndDecorateEveryMatch(find, @"hello") count], 3u);
    });
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.expectMatchesReference({
        pages.hole("main frame match after the same site navigation"_s, { }, @"hello", 0),
        pages.hole("second child frame match after the same site navigation"_s, { 0 }, @"hello", 1),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

TEST_P(FindInteractionOverlayWithSiteIsolation, RemoveLayerDuringFadeLeavesNoContainer)
{
    OverlayPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam() };
    RetainPtr webView { page.webView() };
    page.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    ASSERT_TRUE(waitForFindOverlayContainer(webView)) << "no find overlay container";
    EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));

    page.find().didEndTextSearchOperation(WaitForFindOverlayRemoval::No);
    pauseFindOverlayFade([webView _layerForFindOverlay]);
    [webView _removeLayerForFindOverlay];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _layerForFindOverlay];
    }));
    [webView waitForNextPresentationUpdate];
    auto statistics { findOverlayStatistics(webView) };
    EXPECT_EQ(statistics.tileLayers, 0u);
    EXPECT_EQ(statistics.backingBytes, 0u);
    EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
}

TEST_P(FindInteractionOverlayWithSiteIsolation, CloseDuringFadeReleasesOverlay)
{
    OverlayPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam() };
    RetainPtr webView { page.webView() };
    RetainPtr<NSHashTable<CALayer *>> overlayLayers;
    // Objects that the find session autoreleases would keep the find overlay's views alive until the test ends.
    @autoreleasepool {
        page.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
        ASSERT_TRUE(waitForFindOverlayContainer(webView)) << "no find overlay container";
        EXPECT_TRUE(waitForFindOverlayToFadeIn(webView));
        page.find().didEndTextSearchOperation(WaitForFindOverlayRemoval::No);
        pauseFindOverlayFade([webView _layerForFindOverlay]);
        overlayLayers = findOverlayLayersHeldWeakly(webView);
    }
    EXPECT_GT(liveLayerCount(overlayLayers), 2u);

    @autoreleasepool {
        [webView _close];
    }
    Util::spinRunLoop();
    EXPECT_TRUE(Util::waitFor([&] {
        return !liveLayerCount(overlayLayers);
    }));
}

TEST_P(FindInteractionOverlayWithSiteIsolation, NewPageDuringFadeOutIsDimmedAsWithoutSiteIsolation)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), { }, htmlResources({ { "/next"_s, makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 300px'>next</p>"_s) } }) };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    auto mainFrameHole { pages.hole("first main frame match"_s, { }, @"hello", 0) };
    auto childFrameHole { pages.hole("first child frame match"_s, { 0 }, @"hello", 0) };
    pages.expectMatchesReference({ mainFrameHole, childFrameHole, background("main frame"_s, mainDimPoint), background("child frame"_s, childDimPoint) });

    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester& find) {
        pid_t previousMainFrameProcessIdentifier { processIdentifier(webView, { }) };
        find.didEndTextSearchOperation(WaitForFindOverlayRemoval::No);
        pauseFindOverlayFade([webView _layerForFindOverlay]);
        navigateMainFrame(webView, @"https://a.com/next");
        [webView waitForNextPresentationUpdate];
        EXPECT_EQ(processIdentifier(webView, { }), previousMainFrameProcessIdentifier);
        EXPECT_TRUE([webView _layerForFindOverlay]);
    });

    // The composite reads the model opacity that the fade out has already set to 0.
    auto setFindOverlayLayerOpacity { [&pages](float opacity) {
        pages.forEachWebView([opacity](TestWKWebView *webView, FindInteractionTester&) {
            [CATransaction begin];
            [CATransaction setDisableActions:YES];
            [webView _layerForFindOverlay].opacity = opacity;
            [CATransaction commit];
        });
    } };
    setFindOverlayLayerOpacity(1);
    Vector<Sample> samples {
        { "where the first main frame match was"_s, mainFrameHole.rect, SampleKind::Background },
        { "where the first child frame match was"_s, childFrameHole.rect, SampleKind::Background },
        background("main frame"_s, mainDimPoint),
    };
    EXPECT_TRUE(expectShowsHolesAndBackground(pages.referenceWebView(), samples, "the reference"_s));
    EXPECT_TRUE(expectShowsHolesAndBackground(pages.testedWebView(), samples, "the tested web view"_s));
    setFindOverlayLayerOpacity(0);

    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester&) {
        resumeFindOverlayFade([webView _layerForFindOverlay]);
        EXPECT_TRUE(Util::waitFor([webView] {
            return ![webView _layerForFindOverlay];
        }));
    });
    EXPECT_TRUE(Util::waitFor([&pages] {
        return findOverlayLayerStates(pages.testedWebView()).isEmpty();
    }));
}

TEST_P(FindInteractionOverlayWithSiteIsolation, ContentSizedWebViewPaintsOnlyItsExposedRect)
{
    static constexpr CGSize webViewSize { 390, 20000 };
    static constexpr int matchStep { 250 };
    StringBuilder body;
    body.append(FindTestFixtures::matchStyle);
    for (int top = 20; top < webViewSize.height; top += matchStep)
        body.append("<p style='left: 20px; top: "_s, top, "px'>hello</p>"_s);
    OverlayPage page { FindTestFixtures::singleFrame(body.toString()), GetParam() };
    RetainPtr webView { page.webView() };

    // An app that lays out the web view at its content size scrolls it inside a scroll view of its own.
    RetainPtr enclosingScrollView { adoptNS([[UIScrollView alloc] initWithFrame:[webView window].bounds]) };
    [[webView window] addSubview:enclosingScrollView];
    [enclosingScrollView addSubview:webView];
    [webView setFrame:CGRectMake(0, 0, webViewSize.width, webViewSize.height)];
    [enclosingScrollView setContentSize:webViewSize];
    [enclosingScrollView setContentOffset:CGPointMake(0, 6000)];
    [webView waitForNextPresentationUpdate];
    CGRect exposedRect { CGRectIntersection([webView convertRect:[enclosingScrollView bounds] fromView:enclosingScrollView], [webView bounds]) };
    EXPECT_EQ(CGRectGetMinY(exposedRect), 6000);

    page.find().didBeginTextSearchOperation();
    EXPECT_EQ([decorateEveryMatchBeforeOneUpdate(webView, page.find(), @"hello") count], 80u);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    [webView waitForNextPresentationUpdate];
    auto statistics { findOverlayStatistics(webView) };
    CGFloat deviceScale { [webView traitCollection].displayScale };
    EXPECT_GT(statistics.paintedTiles, 0u);
    CGFloat tileSize { tileSizeInDocument(deviceScale, 1) };
    EXPECT_LE(statistics.tileLayers, tileCount(CGRectInset(exposedRect, 0, -tileSize), tileSize));
    EXPECT_LE(statistics.backingBytes, static_cast<uint64_t>(2 * CGRectGetWidth(exposedRect) * CGRectGetHeight(exposedRect) * deviceScale * deviceScale * 4));
}

void FindInteractionOverlay::checkDocumentOverlay(DocumentOverlayInstallOrder installOrder)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), { .withInternals = true } };
    if (installOrder == DocumentOverlayInstallOrder::BeforeFind)
        pages.installMockDocumentOverlay();
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    if (installOrder == DocumentOverlayInstallOrder::AfterFind)
        pages.installMockDocumentOverlay();

    LayerTreeComposite::MeanColor stroke { };
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        stroke = compositeLayerTree(pages.referenceWebView(), FindOverlayInComposite::Excluded).meanColorInRect(documentOverlayStrokeRect);
        return stroke.green - stroke.red > 150;
    })) << "the sample is not on the document overlay's stroke: " << colorDescription(stroke);
    pages.expectMatchesReference({
        { "document overlay stroke"_s, documentOverlayStrokeRect, installOrder == DocumentOverlayInstallOrder::BeforeFind ? SampleKind::Background : SampleKind::Undimmed },
        pages.hole("first child frame match"_s, { 0 }, @"hello", 0),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

TEST_P(FindInteractionOverlayWithSiteIsolation, DocumentOverlayInstalledAfterFindIsNotDimmed)
{
    checkDocumentOverlay(DocumentOverlayInstallOrder::AfterFind);
}

TEST_P(FindInteractionOverlayWithSiteIsolation, DocumentOverlayInstalledBeforeFindIsDimmedAsWithoutSiteIsolation)
{
    checkDocumentOverlay(DocumentOverlayInstallOrder::BeforeFind);
}

#if ENABLE(UNIFIED_PDF)

TEST_P(FindInteractionOverlayWithSiteIsolation, MainFramePDFUsesWebProcessOverlay)
{
    PagePair pages { "/test.pdf"_s, FindTestFixtures::pdfResources(), GetParam(), { .unifiedPDF = true } };
    pages.forEachWebView([](TestWKWebView *, FindInteractionTester& find) {
        find.didBeginTextSearchOperation();
        EXPECT_GT([decorateEveryMatch(find, @"555") count], 0u);
    });
    pages.expectMatchesReference({
        background("PDF page"_s, CGPointMake(400, 450)),
        background("PDF page"_s, CGPointMake(650, 550)),
        background("PDF page"_s, CGPointMake(150, 550)),
    });
    EXPECT_TRUE(findOverlayLayerStates(pages.testedWebView()).isEmpty());
}

#endif // ENABLE(UNIFIED_PDF)

TEST_P(FindInteractionOverlayWithSiteIsolation, WebProcessSettingDoesNotTurnOnUIProcessOverlay)
{
    RetainPtr configuration { configurationWithInternals() };
    setFindOverlayInUIProcessEnabled(configuration, false);
    setFeatureEnabled(configuration, @"AlwaysUseFindOverlayInUIProcess", true);
    FindTestPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configuration };
    RetainPtr webView { page.webView() };
    [webView objectByEvaluatingJavaScript:@"internals.settings.setFindOverlayInUIProcessEnabled(true)"];
    FindInteractionTester find { webView };

    find.didBeginTextSearchOperation();
    EXPECT_EQ([decorateEveryMatch(find, @"hello") count], 4u);
    EXPECT_TRUE(Util::waitFor([webView] {
        return [[webView _findMatchRectsByFrameForTesting] count] == 1;
    }));
    EXPECT_TRUE(Util::waitFor([webView] {
        return !![webView _layerForFindOverlay];
    }));
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(findOverlayLayerStates(webView).isEmpty());
}

TEST_P(FindInteractionOverlayWithSiteIsolation, SameSiteFrameMatchesHaveHoles)
{
    auto root { FindTestFixtures::mainAndChildFrame("nothing"_s, "hello"_s) };
    root.children[0].host = "a.com"_s;
    PagePair pages { root, GetParam() };
    EXPECT_FALSE(hasOwnProcess(pages.testedWebView(), { 0 }));
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 2);

    pages.expectMatchesReference({
        pages.hole("first child frame match"_s, { 0 }, @"hello", 0),
        pages.hole("second child frame match"_s, { 0 }, @"hello", 1),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

TEST_P(FindInteractionOverlayWithSiteIsolation, DecoratedChildFrameIsDimmedOnce)
{
    auto childFrame { FindTestFixtures::decoratedChildFrame() };
    PagePair pages { "/main"_s, htmlResources(FindTestFixtures::decoratedChildFramePages(childFrame)), GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 3);

    Vector<Sample> samples { pages.hole("main frame match"_s, { }, @"hello"), pages.hole("first child frame match"_s, { 0 }, @"hello", 0) };
    for (auto point : childFrame.pointsInView)
        samples.append(background("main frame"_s, point));
    for (auto point : childFrame.pointsInChildFrame)
        samples.append(background("child frame"_s, clientPointInWebView(pages.referenceWebView(), { 0 }, point)));
    pages.expectMatchesReference(samples);
}

#if ENABLE(IPC_TESTING_API)

TEST_P(FindInteractionOverlayWithSiteIsolation, AddLayerReplyFromAnotherProcessIsIgnored)
{
    RetainPtr configuration { configurationWithFindOverlayInUIProcess() };
    setFeatureEnabled(configuration, @"IPCTestingAPIEnabled", true);
    setFeatureEnabled(configuration, @"IgnoreInvalidMessageWhenIPCTestingAPIEnabled", true);
    FindTestPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configuration };
    RetainPtr webView { page.webView() };
    FindInteractionTester find { webView };

    // The main frame's process answers the first AddLayerForFindOverlay with a layer ID of another process.
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"(() => {"
        "window.addLayerRequestCount = 0;"
        "IPC.addIncomingMessageListener('UI', message => {"
        "    if (message.name !== IPC.messages.WebPage_AddLayerForFindOverlay.name || message.listenerID === undefined)"
        "        return;"
        "    if (!window.addLayerRequestCount++)"
        "        IPC.sendMessage('UI', message.listenerID, IPC.messages.WebPage_AddLayerForFindOverlayReply.name, [{ type: 'bool', value: 1 }, { type: 'uint64_t', value: 77 }, { type: 'uint64_t', value: 999999 }]);"
        "});"
        "return true;"
        "})()"] boolValue]);
    find.didBeginTextSearchOperation();
    EXPECT_EQ([decorateEveryMatch(find, @"hello") count], 4u);
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.addLayerRequestCount"] intValue] == 1;
    }));
    [webView waitForNextPresentationUpdate];
    EXPECT_FALSE([webView _layerForFindOverlay]);

    // Another request goes out only if WKWebView dropped the forged layer ID. WKWebView adds the layer of that request's reply
    // at the next layer tree commit.
    [webView _addLayerForFindOverlay];
    [webView waitForNextPresentationUpdate];
    ASSERT_TRUE([webView _layerForFindOverlay]);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.addLayerRequestCount"] intValue], 2);
    EXPECT_TRUE(waitForFindOverlayContainer(webView));
}

#endif // ENABLE(IPC_TESTING_API)

TEST_P(FindInteractionOverlayWithSiteIsolation, MainFrameScrollKeepsHolesOnMatches)
{
    static constexpr unsigned matchCount { 24 };
    PagePair pages { pageWithMatchEvery100Points(matchCount), GetParam(), { .deviceScale = 3 } };
    RetainPtr webView { pages.testedWebView() };
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", matchCount);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    [webView waitForNextPresentationUpdate];
    auto before { findOverlayStatistics(webView) };

    CGFloat viewHeight { CGRectGetHeight([webView bounds]) };
    CGFloat scrollY { 2 * viewHeight };
    Vector<unsigned> visibleMatches;
    for (unsigned i = 0; i < matchCount; ++i) {
        if (topOfMatchEvery100Points(i) >= scrollY && topOfMatchEvery100Points(i) + 20 <= scrollY + viewHeight)
            visibleMatches.append(i);
    }
    ASSERT_EQ(visibleMatches.size(), 6u);
    {
        // With the main frame's process stopped, only the UI process can update the overlay.
        StoppedProcess stoppedMainFrameProcess { [webView _webProcessIdentifier] };
        [[webView scrollView] setContentOffset:CGPointMake(0, scrollY)];
        [CATransaction flush];
        for (auto i : visibleMatches)
            EXPECT_TRUE(hasHoleAt(webView, CGPointMake(30, topOfMatchEvery100Points(i) + 10))) << "no hole over the match at y = " << topOfMatchEvery100Points(i);
        EXPECT_GT(findOverlayStatistics(webView).updatesUnderLock(), before.updatesUnderLock());
    }

    [[pages.referenceWebView() scrollView] setContentOffset:CGPointMake(0, scrollY)];
    Vector<Sample> samples { background("main frame"_s, mainDimPoint) };
    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester&) {
        [webView waitForNextPresentationUpdate];
    });
    for (auto i : visibleMatches)
        samples.append(pages.hole(makeString("match "_s, i), { }, @"hello", i));
    pages.expectMatchesReference(samples);
}

void FindInteractionOverlay::checkHolesFollowUIProcessScroll(const FrameSpec& root, NOESCAPE const Function<void(TestWKWebView *)>& scroll, CGSize expectedOffset)
{
    OverlayPage page { root, GetParam() };
    RetainPtr webView { page.webView() };
    EXPECT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    [webView _setOverrideDeviceScaleFactor:2];
    [webView waitForNextPresentationUpdate];
    page.beginFindSessionAndDecorateEveryMatch(@"hello", 2);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    [webView waitForNextPresentationUpdate];
    auto rectsBeforeScroll { sortedHoleRects(webView) };
    ASSERT_EQ(rectsBeforeScroll.size(), 2u);

    if (GetParam() == SiteIsolation::On) {
        pid_t mainFrameProcessIdentifier { processIdentifier(webView, { }) };
        pid_t childFrameProcessIdentifier { processIdentifier(webView, { 0 }) };
        StoppedProcess stoppedMainFrameProcess { mainFrameProcessIdentifier };
        StoppedProcess stoppedChildFrameProcess { childFrameProcessIdentifier };
        scroll(webView);
        [CATransaction flush];
        EXPECT_TRUE(areMovedBy(sortedHoleRects(webView), rectsBeforeScroll, expectedOffset));
    } else
        scroll(webView);
    EXPECT_TRUE(Util::waitFor([&] {
        return areMovedBy(sortedHoleRects(webView), rectsBeforeScroll, expectedOffset);
    }));
}

TEST_P(FindInteractionOverlay, ChildFrameHolesFollowContainerScrolledByUIProcess)
{
    checkHolesFollowUIProcessScroll({
        .body = FindTestFixtures::matchStyle,
        .children = { {
            .host = "b.com"_s,
            .body = makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 80px'>hello again</p>"_s),
            .iframeAttributes = "style='display: block; margin: 120px 0 2000px 20px; width: 400px; height: 200px; border: none'"_s,
            .iframeContainerStyle = "position: absolute; left: 20px; top: 40px; width: 500px; height: 400px; overflow: scroll"_s,
        } },
    }, [](TestWKWebView *webView) {
        RetainPtr containerScrollView { childScrollViewWithContentHeight(webView, 2000) };
        ASSERT_TRUE(containerScrollView);
        [containerScrollView setContentOffset:CGPointMake(0, 100)];
    }, CGSizeMake(0, -100));
}

TEST_P(FindInteractionOverlay, FixedCrossSiteFrameHolesFollowMainFrameScroll)
{
    static constexpr CGFloat scrollY { 500 };
    checkHolesFollowUIProcessScroll({
        .body = makeString(FindTestFixtures::matchStyle, "<div style='height: 3000px'></div>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>hello</p><p style='left: 20px; top: 80px'>hello again</p>"_s),
            .iframeAttributes = "style='position: fixed; left: 100px; top: 100px; width: 400px; height: 200px; border: none'"_s,
        } },
    }, [](TestWKWebView *webView) {
        [[webView scrollView] setContentOffset:CGPointMake(0, scrollY)];
    }, CGSizeMake(0, scrollY));
}

// UIKit sets isZooming only while the user pinches, so the test makes isZooming return YES while the test zooms in steps.
TEST_P(FindInteractionOverlayWithSiteIsolation, PinchPaintsOnlyAfterGesture)
{
    static constexpr CGFloat deviceScale { 2 };
    OverlayPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam() };
    RetainPtr webView { page.webView() };
    EXPECT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView waitForNextPresentationUpdate];
    page.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    [webView waitForNextPresentationUpdate];
    auto atGestureBegin { findOverlayStatistics(webView) };

    std::optional<FindOverlayStatistics> beforeGestureEnd;
    {
        InstanceMethodSwizzler zoomingSwizzler { [UIScrollView class], @selector(isZooming), imp_implementationWithBlock(^BOOL(UIScrollView *) {
            return YES;
        }) };
        for (unsigned step = 1; step <= 10; ++step) {
            [webView setZoomScaleSimulatingUserTriggeredZoom:1 + step * 0.1];
            [webView waitForNextPresentationUpdate];
        }
        beforeGestureEnd = findOverlayStatistics(webView);
    }
    EXPECT_GT(beforeGestureEnd->updatesUnderLock(), atGestureBegin.updatesUnderLock());
    EXPECT_EQ(beforeGestureEnd->paintCount, atGestureBegin.paintCount);
    RetainPtr scrollView { [webView scrollView] };
    [webView scrollViewDidEndZooming:scrollView withView:[webView viewForZoomingInScrollView:scrollView] atScale:2];

    CGFloat expectedContentsScale { deviceScale * 2 };
    auto afterGesture { waitForFindOverlayStatistics(webView, [&](auto& statistics) {
        return std::abs(statistics.contentsScale - expectedContentsScale) < 0.01;
    }) };
    EXPECT_NEAR(afterGesture.contentsScale, expectedContentsScale, 0.01);
    EXPECT_GT(afterGesture.paintedTiles, 0u);
    // A tile can be painted more than once after the gesture.
    EXPECT_GE(afterGesture.paintCount - beforeGestureEnd->paintCount, afterGesture.paintedTiles);
}

TEST_P(FindInteractionOverlayWithSiteIsolation, AnimatedZoomPaintsOnlyAtFinalScale)
{
    static constexpr CGFloat deviceScale { 2 };
    OverlayPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam() };
    RetainPtr webView { page.webView() };
    EXPECT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView waitForNextPresentationUpdate];
    page.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    zoomAtTopLeft(webView, 3);
    auto beforeZoom { waitForFindOverlayStatistics(webView, [&](auto& statistics) {
        return std::abs(statistics.contentsScale - deviceScale * 3) < 0.01;
    }) };

    // Zooming out shows tiles that the overlay has not painted at the old scale.
    RetainPtr scrollView { [webView scrollView] };
    [scrollView setZoomScale:1 animated:YES];
    std::optional<FindOverlayStatistics> duringZoom;
    EXPECT_TRUE(Util::waitFor([&] {
        auto statistics { findOverlayStatistics(webView) };
        if ([scrollView _wk_isZoomAnimating]) {
            duringZoom = WTF::move(statistics);
            return false;
        }
        return [scrollView zoomScale] == 1;
    }));
    ASSERT_TRUE(duringZoom) << "the zoom animation ended before the find overlay was read";
    EXPECT_GT(duringZoom->updatesUnderLock(), beforeZoom.updatesUnderLock());
    EXPECT_EQ(duringZoom->paintCount, beforeZoom.paintCount);
    waitForFindOverlayStatistics(webView, [&](auto& statistics) {
        return std::abs(statistics.contentsScale - deviceScale) < 0.01;
    });
    Vector<Sample> holes {
        { "main frame match"_s, CGRectInset(matchRect(webView, { }, @"hello", 0), 1, 1), SampleKind::Hole },
        { "child frame match"_s, CGRectInset(matchRect(webView, { 0 }, @"hello", 0), 1, 1), SampleKind::Hole },
    };
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        return showsHolesAndBackground(webView, holes);
    }));
}

TEST_P(FindInteractionOverlayWithSiteIsolation, ZoomKeepsHolesOnMatches)
{
    static constexpr CGFloat deviceScale { 2 };
    static constexpr CGFloat zoomScale { 2 };
    PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), { .deviceScale = deviceScale } };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester&) {
        zoomAtTopLeft(webView, zoomScale);
    });
    EXPECT_NEAR(waitForFindOverlayStatistics(pages.testedWebView(), [](auto& statistics) {
        return std::abs(statistics.contentsScale - deviceScale * zoomScale) < 0.01;
    }).contentsScale, deviceScale * zoomScale, 0.01);
    pages.expectMatchesReference({
        pages.hole("main frame match"_s, { }, @"hello", 0),
        pages.hole("child frame match"_s, { 0 }, @"hello", 0),
    });
}

TEST_P(FindInteractionOverlayWithSiteIsolation, AnimatedResizeKeepsHolesOnMatches)
{
    StringBuilder text;
    for (unsigned i = 0; i < 40; ++i)
        text.append("hello world "_s);
    OverlayPage page { FindTestFixtures::singleFrame(makeString(FindTestFixtures::matchStyle, "<div id='text' style='margin: 20px; font: 16px/20px monospace'>"_s, text.toString(), "</div>"_s)), GetParam() };
    RetainPtr webView { page.webView() };
    page.beginFindSessionAndDecorateEveryMatch(@"hello", 40);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    [webView waitForNextPresentationUpdate];
    auto lastMatchCenter { [webView] {
        RetainPtr<NSArray<NSNumber *>> center { [visibleMatchCenters(webView, frameInfo(webView, { }), @"text", @"hello") lastObject] };
        return CGPointMake(center[0].doubleValue, center[1].doubleValue);
    } };
    CGPoint lastMatchCenterBeforeResize { lastMatchCenter() };
    auto before { findOverlayStatistics(webView) };

    {
        StoppedProcess stoppedMainFrameProcess { [webView _webProcessIdentifier] };
        [webView _beginAnimatedResizeWithUpdates:^{
            [webView setFrame:CGRectMake(0, 0, 600, 800)];
        }];
        [CATransaction flush];
        EXPECT_GT(findOverlayStatistics(webView).updatesUnderLock(), before.updatesUnderLock());
    }
    CGPoint lastMatchCenterAfterResize { lastMatchCenterBeforeResize };
    EXPECT_TRUE(Util::waitFor([&] {
        lastMatchCenterAfterResize = lastMatchCenter();
        return std::hypot(lastMatchCenterAfterResize.x - lastMatchCenterBeforeResize.x, lastMatchCenterAfterResize.y - lastMatchCenterBeforeResize.y) > 20;
    })) << "the text did not wrap at the new width";
    EXPECT_TRUE(Util::waitFor([&] {
        return hasHoleAt(webView, lastMatchCenterAfterResize);
    }));
    [webView _endAnimatedResize];
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        return showsHolesAndBackground(webView, {
            { "last match"_s, CGRectInset(matchRect(webView, { }, @"hello", 39), 1, 1), SampleKind::Hole },
            background("main frame"_s, CGPointMake(500, 700)),
        });
    }));
}

#if HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)

TEST_P(FindInteractionOverlayWithSiteIsolation, OverlayFollowsLiveResize)
{
    static constexpr CGFloat deviceScale { 2 };
    OverlayPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam() };
    RetainPtr webView { page.webView() };
    EXPECT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    [webView _setOverrideDeviceScaleFactor:deviceScale];
    [webView waitForNextPresentationUpdate];
    page.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    [webView waitForNextPresentationUpdate];
    auto before { findOverlayStatistics(webView) };

    [webView _beginLiveResize];
    [webView setFrame:CGRectMake(0, 0, 700, 600)];
    // The web process paints its find overlay again when a commit during a live resize moves a match.
    [webView objectByEvaluatingJavaScript:@"document.querySelector('p').style.top = '300px'; true"];
    EXPECT_TRUE(Util::waitFor([&] {
        return hasHoleAt(webView, CGPointMake(30, 310));
    }));
    auto duringResize { waitForFindOverlayStatistics(webView, [&](auto& statistics) {
        return statistics.paintCount > before.paintCount;
    }) };
    EXPECT_GT(duringResize.paintCount, before.paintCount);
    [webView _endLiveResize:NO];
    [webView waitForNextPresentationUpdate];

    EXPECT_TRUE(waitForFindOverlayLayer(webView, [](auto& layer) {
        return isFramedByLayerForFindOverlay(layer);
    }));
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        return showsHolesAndBackground(webView, {
            { "main frame match"_s, CGRectInset(matchRect(webView, { }, @"hello", 1), 1, 1), SampleKind::Hole },
            { "child frame match"_s, CGRectInset(matchRect(webView, { 0 }, @"hello", 1), 1, 1), SampleKind::Hole },
            background("main frame"_s, CGPointMake(650, 100)),
            background("main frame"_s, CGPointMake(650, 500)),
            background("child frame"_s, childDimPoint),
        });
    }));
}

#endif // HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)

// In the background, the UI process suspends the page's process by itself.
TEST_P(FindInteractionOverlayWithSiteIsolation, VisibleTileSurfacesAreVolatileAfterProcessSuspension)
{
    OverlayPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam() };
    RetainPtr webView { page.webView() };
    EXPECT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    page.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    [webView waitForNextPresentationUpdate];
    findOverlayStatistics(webView);
    auto surfaces { paintedTileSurfaces(webView) };
    ASSERT_FALSE(surfaces.isEmpty());
    Sample mainFrameMatch { "main frame match"_s, CGRectInset(matchRect(webView, { }, @"hello", 1), 1, 1), SampleKind::Hole };
    Sample childFrameMatch { "child frame match"_s, CGRectInset(matchRect(webView, { 0 }, @"hello", 1), 1, 1), SampleKind::Hole };

    {
        postApplicationBackgroundNotifications(webView);
        auto postForegroundNotifications { makeScopeExit([webView] {
            postApplicationForegroundNotifications(webView);
        }) };
        [webView waitUntilActivityStateUpdateDone];
        EXPECT_EQ(findOverlayLayerStates(webView).size(), 1u) << "the find session ended in the background";
        EXPECT_TRUE(purgeSurfacesOnceVolatile(surfaces));
        [webView _setFindOverlayHoldsTilePaintsForTesting:YES];
    }
    [webView waitForNextPresentationUpdate];
    EXPECT_FALSE(showsHolesAndBackground(webView, { mainFrameMatch }));
    [webView _setFindOverlayHoldsTilePaintsForTesting:NO];
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        return showsHolesAndBackground(webView, { mainFrameMatch, childFrameMatch });
    }));
}

TEST_P(FindInteractionOverlayWithSiteIsolation, KeyboardInsetChangeKeepsHoles)
{
    static constexpr unsigned matchCount { 8 };
    PagePair pages { pageWithMatchEvery100Points(matchCount), GetParam(), { .deviceScale = 3 } };
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", matchCount);
    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester&) {
        [webView _setObscuredInsets:UIEdgeInsetsMake(0, 0, 300, 0)];
        [webView waitForNextPresentationUpdate];
    });
    pages.expectMatchesReference({
        pages.hole("match above the inset"_s, { }, @"hello", 1),
        pages.hole("match under the inset"_s, { }, @"hello", 4),
        pages.hole("match under the inset below the tiles of the unobscured rect"_s, { }, @"hello", 5),
        background("main frame"_s, mainDimPoint),
    });
}

TEST_P(FindInteractionOverlayWithSiteIsolation, OffscreenTilesReleaseTheirSurfaces)
{
    PagePair pages { FindTestFixtures::matchesAtTopAndBottomOfTallPage(), GetParam() };
    RetainPtr webView { pages.testedWebView() };
    auto initialSurfaces { tileSurfacesAfterFindInTallPage(pages, GetParam()) };
    ASSERT_FALSE(initialSurfaces.isEmpty());

    [[webView scrollView] setContentOffset:CGPointMake(0, 4000)];
    [webView waitForNextPresentationUpdate];
    findOverlayStatistics(webView);
    auto offscreenSurfaces { surfacesOutsideLayerTree(webView, initialSurfaces) };
    ASSERT_FALSE(offscreenSurfaces.isEmpty());
    initialSurfaces.clear();
    EXPECT_TRUE(waitForSurfacesToBeReleased(offscreenSurfaces)) << "a tile surface outside the tile coverage stays alive";

    [[webView scrollView] setContentOffset:CGPointZero];
    [webView waitForNextPresentationUpdate];
    pages.expectMatchesReference(holesAtTopOfTallPage(pages));
}

TEST_P(FindInteractionOverlayWithSiteIsolation, TileScrolledIntoViewShowsDimmingUntilPainted)
{
    PagePair pages { FindTestFixtures::matchesAtTopAndBottomOfTallPage(), GetParam() };
    RetainPtr webView { pages.testedWebView() };
    tileSurfacesAfterFindInTallPage(pages, GetParam());
    findOverlayStatistics(webView);

    [webView _setFindOverlayHoldsTilePaintsForTesting:YES];
    // At a scroll to 4800, the view shows the match at y = 5000.
    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester&) {
        [[webView scrollView] setContentOffset:CGPointMake(0, 4800)];
        [webView waitForNextPresentationUpdate];
    });
    auto statistics { findOverlayStatistics(webView) };
    EXPECT_GE(statistics.heldPaintCount, 1u);
    EXPECT_FALSE(showsHolesAndBackground(webView, { { "main frame match at y = 5000"_s, CGRectInset(matchRect(webView, { }, @"hello", 3), 1, 1), SampleKind::Hole } })) << "the tile shows its hole before the tile is painted";
    EXPECT_TRUE(showsHolesAndBackground(webView, { background("main frame"_s, mainDimPoint) })) << "the tile does not show the dimming color";

    [webView _setFindOverlayHoldsTilePaintsForTesting:NO];
    pages.expectMatchesReference({ pages.hole("main frame match at y = 5000"_s, { }, @"hello", 3) });
}

TEST_P(FindInteractionOverlay, HighlightedMatchInCrossSiteFrameMatchesWithoutSiteIsolation)
{
    PagePair pages { FindTestFixtures::wrappedMatchInChildFrame(), GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndHighlightMatch(@"matching text", 2, 0);
    pages.expectHighlightedMatchMatchesReference(wrappedMatchHighlightSamples(pages.referenceWebView(), { 0 }));
}

TEST_P(FindInteractionOverlayWithSiteIsolation, HighlightedMatchInScrolledCrossSiteFrameMatchesWithoutSiteIsolation)
{
    auto root { FindTestFixtures::wrappedMatchInChildFrame() };
    root.children[0].body = makeString(FindTestFixtures::wrappedMatchStyle, FindTestFixtures::wrappedMatch(40, 190), "<p style='left: 40px; top: 350px'>matching text</p><div style='height: 2000px'></div>"_s);
    PagePair pages { root, GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester&) {
        [webView objectByEvaluatingJavaScript:@"document.scrollingElement.scrollTop = 150; true" inFrame:frameInfo(webView, { 0 })];
        [webView waitForNextPresentationUpdate];
        EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollY" inFrame:frameInfo(webView, { 0 })] intValue], 150);
    });
    pages.beginFindSessionAndHighlightMatch(@"matching text", 2, 0);
    pages.expectHighlightedMatchMatchesReference(wrappedMatchHighlightSamples(pages.referenceWebView(), { 0 }));
}

TEST_P(FindInteractionOverlayWithSiteIsolation, HighlightedMatchInScaledCrossSiteFrameMatchesWithoutSiteIsolation)
{
    auto root { FindTestFixtures::wrappedMatchInChildFrame() };
    root.children[0].iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 300px; border: none; transform: scale(1.5); transform-origin: 0 0'"_s;
    PagePair pages { root, GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndHighlightMatch(@"matching text", 2, 0);
    auto samples { wrappedMatchHighlightSamples(pages.referenceWebView(), { 0 }) };
    ASSERT_EQ(samples.size(), 6u);
    auto lines { matchRectsInWebView(pages.referenceWebView(), { 0 }, @"matching text", 0) };
    ASSERT_EQ(lines.size(), 2u);
    // With site isolation, the find hole of a scaled cross-site frame is rounded out twice, so the hole starts 1 point higher.
    EXPECT_TRUE(samples.removeFirstMatching([](auto& sample) {
        return sample.description == "top left corner of the highlight"_s;
    }));
    samples.append({ "second line of the highlighted match"_s, CGRectInset(lines[1], 1, 1) });
    pages.expectHighlightedMatchMatchesReference(samples);
}

TEST_P(FindInteractionOverlay, HighlightedMatchPartlyClippedByItsFrame)
{
    auto root { FindTestFixtures::wrappedMatchInChildFrame() };
    root.children[0].body = makeString(FindTestFixtures::wrappedMatchStyle, FindTestFixtures::wrappedMatch(340, 40), "<p style='left: 40px; top: 200px'>matching text</p>"_s);
    PagePair pages { root, GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndHighlightMatch(@"matching text", 2, 0);

    auto lines { matchRectsInWebView(pages.referenceWebView(), { 0 }, @"matching text", 0) };
    ASSERT_EQ(lines.size(), 2u);
    CGRect first { lines[0] };
    CGFloat childFrameRightEdge { 500 };
    ASSERT_GT(CGRectGetMaxX(first), childFrameRightEdge + 20);
    Vector<HighlightSample> samples {
        { "above the first line's text in TextIndicator's margin"_s, CGRectMake(CGRectGetMinX(first) + 20, CGRectGetMinY(first) - 0.75, 1, 0.5) },
        { "first line of the highlighted match inside the child frame"_s, CGRectMake(CGRectGetMinX(first) + 1, CGRectGetMinY(first) + 1, childFrameRightEdge - CGRectGetMinX(first) - 2, CGRectGetHeight(first) - 2) },
        { "top left corner of the highlight"_s, CGRectMake(CGRectGetMinX(first) - 1, CGRectGetMinY(first) - 1, 1, 1) },
    };
    CGRect outsideChildFrame { CGRectMake(childFrameRightEdge + 4, CGRectGetMinY(first) + 1, CGRectGetMaxX(first) - childFrameRightEdge - 6, CGRectGetHeight(first) - 2) };
    bool childFrameIsRootFrame { hasOwnProcess(pages.testedWebView(), { 0 }) };
    if (!childFrameIsRootFrame)
        samples.append({ "first line of the highlighted match outside the child frame"_s, outsideChildFrame });
    pages.expectHighlightedMatchMatchesReference(samples);
    // The web process overlay draws the highlighted match over the parent frame, and the UI process clips the highlighted match to the child frame.
    if (childFrameIsRootFrame)
        EXPECT_TRUE(expectShowsHolesAndBackground(pages.testedWebView(), { { "first line of the highlighted match outside the child frame"_s, outsideChildFrame, SampleKind::Background } }, "the tested web view"_s));
}

TEST_P(FindInteractionOverlay, HighlightedMatchRefreshedWhenTextRepaintsInPlace)
{
    PagePair pages { FindTestFixtures::wrappedMatchInChildFrame(), GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndHighlightMatch(@"matching text", 2, 0);
    auto samples { wrappedMatchHighlightSamples(pages.referenceWebView(), { 0 }) };
    pages.expectHighlightedMatchMatchesReference(samples, "before the text turns bold"_s);
    if (HasFailure())
        return;
    auto receivedCountBefore { findOverlayStatistics(pages.testedWebView()).receivedTextIndicatorCount };

    // TextIndicator draws the text black, so the text turns bold. In Courier, bold changes the glyphs and not the text rects.
    auto referenceBeforeBold { compositeLayerTree(pages.referenceWebView()).meanColorInRect(samples[1].rect) };
    pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester&) {
        [webView objectByEvaluatingJavaScript:@"document.querySelector('p').style.fontWeight = 'bold'; true" inFrame:frameInfo(webView, { 0 })];
        [webView waitForNextPresentationUpdate];
    });
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        return largestChannelDifference(compositeLayerTree(pages.referenceWebView()).meanColorInRect(samples[1].rect), referenceBeforeBold) > 3;
    })) << "the reference's text indicator does not show the bold text";
    EXPECT_EQ(wrappedMatchHighlightSamples(pages.referenceWebView(), { 0 })[0].rect.origin.x, samples[0].rect.origin.x) << "the bold text moved the match";
    pages.expectHighlightedMatchMatchesReference(samples, "after the text turns bold"_s);
    EXPECT_GE(findOverlayStatistics(pages.testedWebView()).receivedTextIndicatorCount - receivedCountBefore, 1u);
}

TEST_P(FindInteractionOverlay, HighlightedMatchInCrossSiteFrameKeptAfterPageSetsTextAgain)
{
    PagePair pages { FindTestFixtures::wrappedMatchInChildFrame(), GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    RetainPtr<NSOrderedSet<UITextRange *>> ranges[2];
    size_t index { 0 };
    pages.forEachWebView([&](TestWKWebView *, FindInteractionTester& find) {
        find.didBeginTextSearchOperation();
        ranges[index] = decorateEveryMatch(find, @"matching text");
        EXPECT_EQ([ranges[index] count], 2u);
        find.decorateFoundTextRange([ranges[index] firstObject], UITextSearchFoundTextStyleHighlighted);
        ++index;
    });
    auto samples { wrappedMatchHighlightSamples(pages.referenceWebView(), { 0 }) };
    pages.expectHighlightedMatchMatchesReference(samples, "before the page sets the text again"_s);
    if (HasFailure())
        return;

    // Setting a text node's data removes the markers of both matches and keeps the highlighted range. Removing markers does not
    // update the match rects, so the Normal decoration of the other match makes the web process send the match rects again.
    index = 0;
    pages.forEachWebView([&](TestWKWebView *webView, FindInteractionTester& find) {
        [webView objectByEvaluatingJavaScript:@"for (const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT); walker.nextNode();) walker.currentNode.data = walker.currentNode.data; true" inFrame:frameInfo(webView, { 0 })];
        find.decorateFoundTextRange([ranges[index++] lastObject], UITextSearchFoundTextStyleNormal);
    });
    auto rootFrameID { frameIdentifier(frameInfo(pages.testedWebView(), GetParam() == SiteIsolation::On ? Vector<unsigned> { 0 } : Vector<unsigned> { })) };
    ASSERT_TRUE(waitForFindMatchRectCount(pages.testedWebView(), rootFrameID, 0)) << "the root frame still has " << findMatchRects(pages.testedWebView(), rootFrameID).size() << " match rects";
    pages.expectHighlightedMatchMatchesReference(samples, "after the page sets the text again"_s);
}

TEST_P(FindInteractionOverlayWithSiteIsolation, HighlightedMatchMovingBetweenProcessesShowsOneHighlightedMatch)
{
    OverlayPage page { FindTestFixtures::wrappedMatchInMainAndChildFrame(), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    page.find().didBeginTextSearchOperation();
    auto ranges { decorateEveryMatch(page.find(), @"matching text") };
    ASSERT_EQ([ranges count], 3u);
    CGRect mainFrameMatch { matchRect(webView, { }, @"matching text", 0) };
    CGRect childFrameMatch { matchRect(webView, { 0 }, @"matching text", 0) };
    pid_t mainFrameProcessIdentifier { processIdentifier(webView, { }) };

    unsigned largestTextIndicatorLayerCount { 0 };
    auto showsOnlyTextIndicatorOver { [&largestTextIndicatorLayerCount, webView](CGRect highlightedMatch) {
        largestTextIndicatorLayerCount = std::max(largestTextIndicatorLayerCount, textIndicatorLayerCount(webView));
        return textIndicatorRectContainsCenterOf(webView, highlightedMatch) && textIndicatorLayerCount(webView) == 1;
    } };
    auto highlight { [&page, &ranges, &showsOnlyTextIndicatorOver, webView](std::optional<NSUInteger> previous, NSUInteger next, CGRect highlightedMatch) {
        if (previous)
            page.find().decorateFoundTextRange([ranges objectAtIndex:*previous], UITextSearchFoundTextStyleFound);
        page.find().decorateFoundTextRange([ranges objectAtIndex:next], UITextSearchFoundTextStyleHighlighted);
        bool showsTextIndicator { Util::waitFor([&] {
            return showsOnlyTextIndicatorOver(highlightedMatch);
        }) };
        findOverlayStatistics(webView);
        return showsTextIndicator && showsOnlyTextIndicatorOver(highlightedMatch);
    } };
    ASSERT_TRUE(highlight(std::nullopt, 0, mainFrameMatch)) << "the main frame's match";
    ASSERT_TRUE(highlight(0, 1, childFrameMatch)) << "the child frame's match";
    ASSERT_TRUE(highlight(1, 0, mainFrameMatch)) << "the main frame's match again";
    EXPECT_LE(largestTextIndicatorLayerCount, 1u);

    // The stopped main frame process cannot send the main frame's cleared text indicator, so the UI process keeps the main
    // frame's text indicator while the child frame's arrives.
    {
        StoppedProcess stoppedMainFrameProcess { mainFrameProcessIdentifier };
        [webView decorateFoundTextRange:[ranges objectAtIndex:0] inDocument:nil usingStyle:UITextSearchFoundTextStyleFound];
        [webView decorateFoundTextRange:[ranges objectAtIndex:1] inDocument:nil usingStyle:UITextSearchFoundTextStyleHighlighted];
        EXPECT_TRUE(Util::waitFor([&] {
            return showsOnlyTextIndicatorOver(childFrameMatch);
        })) << "the child frame's text indicator does not replace the main frame's";
    }
    EXPECT_TRUE(Util::waitFor([&] {
        return showsOnlyTextIndicatorOver(childFrameMatch);
    }));
    EXPECT_LE(largestTextIndicatorLayerCount, 1u);
}

TEST_P(FindInteractionOverlay, HighlightedMatchFollowsChildFrameScrolledByUIProcess)
{
    auto root { FindTestFixtures::wrappedMatchInChildFrame() };
    root.children[0].body = makeString(FindTestFixtures::wrappedMatchStyle, FindTestFixtures::wrappedMatch(40, 200), "<p style='left: 40px; top: 1200px'>matching text</p><div style='height: 2000px'></div>"_s);
    OverlayPage page { root, GetParam() };
    RetainPtr webView { page.webView() };
    EXPECT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    page.beginFindSessionAndHighlightMatch(@"matching text", 2, 0);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    CGRect highlightedMatch { matchRect(webView, { 0 }, @"matching text", 0) };
    ASSERT_TRUE(Util::waitFor([&] {
        return textIndicatorRectContainsCenterOf(webView, highlightedMatch);
    }));
    [webView waitForNextPresentationUpdate];
    findOverlayStatistics(webView);
    CGRect textIndicatorBeforeScroll { [webView _findOverlayTextIndicatorRectForTesting] };
    auto holesBeforeScroll { sortedHoleRects(webView) };
    ASSERT_EQ(holesBeforeScroll.size(), 2u);
    RetainPtr childFrameScrollView { childScrollViewWithContentHeight(webView, 2000) };
    ASSERT_TRUE(childFrameScrollView);

    auto movedByScroll { [webView, textIndicatorBeforeScroll, &holesBeforeScroll] {
        CGRect textIndicator { [webView _findOverlayTextIndicatorRectForTesting] };
        return !CGRectIsNull(textIndicator) && std::abs(CGRectGetMinX(textIndicator) - CGRectGetMinX(textIndicatorBeforeScroll)) <= 1
            && std::abs(CGRectGetMinY(textIndicator) - (CGRectGetMinY(textIndicatorBeforeScroll) - 150)) <= 1 && areMovedBy(sortedHoleRects(webView), holesBeforeScroll, CGSizeMake(0, -150));
    } };
    if (GetParam() == SiteIsolation::On) {
        pid_t mainFrameProcessIdentifier { processIdentifier(webView, { }) };
        pid_t childFrameProcessIdentifier { processIdentifier(webView, { 0 }) };
        StoppedProcess stoppedMainFrameProcess { mainFrameProcessIdentifier };
        StoppedProcess stoppedChildFrameProcess { childFrameProcessIdentifier };
        [childFrameScrollView setContentOffset:CGPointMake(0, 150)];
        [CATransaction flush];
        EXPECT_TRUE(movedByScroll()) << "the text indicator is at " << rectDescription([webView _findOverlayTextIndicatorRectForTesting]) << " after the scroll and was at " << rectDescription(textIndicatorBeforeScroll);
    } else
        [childFrameScrollView setContentOffset:CGPointMake(0, 150)];
    EXPECT_TRUE(Util::waitFor(movedByScroll));
}

TEST_P(FindInteractionOverlay, HighlightedMatchKeptThroughFindSessionEndFade)
{
    OverlayPage page { FindTestFixtures::wrappedMatchInChildFrame(), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    page.beginFindSessionAndHighlightMatch(@"matching text", 2, 0);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    CGRect highlightedMatch { matchRect(webView, { 0 }, @"matching text", 0) };
    ASSERT_TRUE(Util::waitFor([&] {
        return textIndicatorRectContainsCenterOf(webView, highlightedMatch);
    }));
    auto statisticsBeforeEnd { findOverlayStatistics(webView) };
    CGRect textIndicatorBeforeEnd { [webView _findOverlayTextIndicatorRectForTesting] };
    RetainPtr<id> contentsBeforeEnd { textIndicatorContents(webView) };
    ASSERT_TRUE(contentsBeforeEnd);

    // UITextSearchingFindSession clears the decorations right before it ends the find session.
    [webView clearAllDecoratedFoundText];
    [webView didEndTextSearchOperation];
    pauseFindOverlayFade([webView _layerForFindOverlay]);
    EXPECT_TRUE(Util::waitFor([&] {
        return findOverlayStatistics(webView).receivedTextIndicatorCount > statisticsBeforeEnd.receivedTextIndicatorCount;
    })) << "no web process sent the cleared text indicator";
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(textIndicatorLayerCount(webView), 1u);
    EXPECT_TRUE(CGRectEqualToRect([webView _findOverlayTextIndicatorRectForTesting], textIndicatorBeforeEnd));
    EXPECT_EQ(textIndicatorContents(webView), contentsBeforeEnd.get());

    resumeFindOverlayFade([webView _layerForFindOverlay]);
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _layerForFindOverlay];
    }));
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(findOverlayStatistics(webView).textIndicatorLayers, 0u);
    EXPECT_TRUE(CGRectIsNull([webView _findOverlayTextIndicatorRectForTesting]));
}

TEST_P(FindInteractionOverlay, HighlightedMatchReturnsWhenFindSessionRestartsWithoutClear)
{
    OverlayPage page { FindTestFixtures::wrappedMatchInChildFrame(), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    page.beginFindSessionAndHighlightMatch(@"matching text", 2, 0);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    CGRect highlightedMatch { matchRect(webView, { 0 }, @"matching text", 0) };
    ASSERT_TRUE(Util::waitFor([&] {
        return textIndicatorRectContainsCenterOf(webView, highlightedMatch);
    }));

    page.find().didEndTextSearchOperation();
    waitForFindOverlayStatistics(webView, [](auto& statistics) {
        return !statistics.textIndicatorLayers;
    });
    page.find().didBeginTextSearchOperation();
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    EXPECT_TRUE(Util::waitFor([&] {
        return textIndicatorRectContainsCenterOf(webView, highlightedMatch);
    })) << "the highlighted match does not show again";
    findOverlayStatistics(webView);
    auto layers { findOverlayLayerStates(webView) };
    ASSERT_EQ(layers.size(), 1u);
    EXPECT_EQ(layers[0].textIndicatorLayerCount, 1u);
    EXPECT_TRUE(layers[0].textIndicatorIsLastSublayer) << "the tiles shown again are above the text indicator";
}

TEST_P(FindInteractionOverlay, HighlightedMatchRemovedWithItsFrame)
{
    OverlayPage page { FindTestFixtures::wrappedMatchInMainAndChildFrame(), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    page.beginFindSessionAndHighlightMatch(@"matching text", 3, 1);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    CGPoint mainFrameMatchCenter { firstLineCenter(webView, { }, @"matching text") };
    CGRect childFrameMatch { matchRect(webView, { 0 }, @"matching text", 0) };
    ASSERT_TRUE(Util::waitFor([&] {
        return textIndicatorRectContainsCenterOf(webView, childFrameMatch);
    }));

    [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').remove(); true"];
    EXPECT_TRUE(Util::waitFor([&] {
        return CGRectIsNull([webView _findOverlayTextIndicatorRectForTesting]) && !textIndicatorLayerCount(webView);
    }));
    EXPECT_EQ(findOverlayStatistics(webView).textIndicatorLayers, 0u);
    EXPECT_EQ(findOverlayLayerStates(webView).size(), 1u) << "the find overlay went away with the child frame";
    EXPECT_TRUE(hasHoleAt(webView, mainFrameMatchCenter));
}

TEST_P(FindInteractionOverlayWithSiteIsolation, HighlightedMatchRemovedWhenItsFrameCrashes)
{
    OverlayPage page { FindTestFixtures::wrappedMatchInMainAndChildFrame(), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    page.find().didBeginTextSearchOperation();
    auto ranges { decorateEveryMatch(page.find(), @"matching text") };
    ASSERT_EQ([ranges count], 3u);
    page.find().decorateFoundTextRange([ranges objectAtIndex:1], UITextSearchFoundTextStyleHighlighted);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    CGRect mainFrameMatch { matchRect(webView, { }, @"matching text", 0) };
    CGPoint mainFrameMatchCenter { firstLineCenter(webView, { }, @"matching text") };
    CGRect childFrameMatch { matchRect(webView, { 0 }, @"matching text", 0) };
    ASSERT_TRUE(Util::waitFor([&] {
        return textIndicatorRectContainsCenterOf(webView, childFrameMatch);
    }));

    pid_t childFrameProcessIdentifier { processIdentifier(webView, { 0 }) };
    ASSERT_GT(childFrameProcessIdentifier, 0);
    killProcessAndWaitForExit(childFrameProcessIdentifier);
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(Util::waitFor([&] {
        return CGRectIsNull([webView _findOverlayTextIndicatorRectForTesting]) && !textIndicatorLayerCount(webView);
    })) << "the text indicator of the crashed frame's match stays";
    EXPECT_EQ(findOverlayStatistics(webView).textIndicatorLayers, 0u);
    EXPECT_EQ(findOverlayLayerStates(webView).size(), 1u) << "the find overlay went away with the child frame's process";
    EXPECT_TRUE(hasHoleAt(webView, mainFrameMatchCenter));

    page.find().decorateFoundTextRange([ranges objectAtIndex:1], UITextSearchFoundTextStyleFound);
    page.find().decorateFoundTextRange([ranges objectAtIndex:0], UITextSearchFoundTextStyleHighlighted);
    EXPECT_TRUE(Util::waitFor([&] {
        return textIndicatorRectContainsCenterOf(webView, mainFrameMatch);
    })) << "the main frame's match does not become the highlighted match";
    findOverlayStatistics(webView);
    EXPECT_EQ(textIndicatorLayerCount(webView), 1u);
}

TEST_P(FindInteractionOverlay, HighlightedMatchNotReplacedByOtherTextIndicators)
{
    OverlayPage page { FindTestFixtures::wrappedMatchInChildFrame("fragment target"_s), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    page.beginFindSessionAndHighlightMatch(@"matching text", 2, 0);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    CGRect highlightedMatch { matchRect(webView, { 0 }, @"matching text", 0) };
    ASSERT_TRUE(Util::waitFor([&] {
        return textIndicatorRectContainsCenterOf(webView, highlightedMatch);
    }));
    findOverlayStatistics(webView);
    CGRect textIndicatorBefore { [webView _findOverlayTextIndicatorRectForTesting] };
    RetainPtr<id> contentsBefore { textIndicatorContents(webView) };
    EXPECT_TRUE(CGRectIsNull(FindStateSnapshot::capture(webView).textIndicatorRect));

    // WebPageProxy fades the text fragment's TextIndicator out right after showing the TextIndicator.
    [webView _setTextIndicatorFadeSuspendedForTesting:YES];
    [webView objectByEvaluatingJavaScript:@"location.hash = ':~:text=fragment%20target'; true"];
    EXPECT_TRUE(Util::waitFor([&] {
        return !CGRectIsNull(FindStateSnapshot::capture(webView).textIndicatorRect);
    })) << "the text fragment shows no text indicator";
    findOverlayStatistics(webView);
    EXPECT_EQ(textIndicatorLayerCount(webView), 1u);
    EXPECT_TRUE(CGRectEqualToRect([webView _findOverlayTextIndicatorRectForTesting], textIndicatorBefore));
    EXPECT_EQ(textIndicatorContents(webView), contentsBefore.get());
}

TEST_P(FindInteractionOverlay, HighlightedMatchSentOnlyWhenChanged)
{
    auto root { FindTestFixtures::wrappedMatchInChildFrame() };
    root.children[0].body = makeString(root.children[0].body, "<div id='changing' style='position: absolute; left: 300px; top: 250px; width: 20px; height: 20px; background: rgb(0, 0, 0)'></div>"_s);
    OverlayPage page { root, GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    page.beginFindSessionAndHighlightMatch(@"matching text", 2, 0);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    CGRect highlightedMatch { matchRect(webView, { 0 }, @"matching text", 0) };
    ASSERT_TRUE(Util::waitFor([&] {
        return textIndicatorRectContainsCenterOf(webView, highlightedMatch);
    }));
    [webView waitForNextPresentationUpdate];
    auto receivedCountBefore { findOverlayStatistics(webView).receivedTextIndicatorCount };
    CGPoint changingCenter { clientPointInWebView(webView, { 0 }, CGPointMake(310, 260)) };
    CGRect changingRect { CGRectMake(changingCenter.x - 4, changingCenter.y - 4, 8, 8) };

    for (int step = 1; step <= 10; ++step) {
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"changing.style.background = 'rgb(%d, 0, 0)'; true", step * 20] inFrame:frameInfo(webView, { 0 })];
        // The color change shows that the child frame's rendering update reached the UI process.
        EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
            return std::abs(compositeLayerTree(webView, FindOverlayInComposite::Excluded).meanColorInRect(changingRect).red - step * 20) <= 3;
        })) << "step " << step;
    }
    EXPECT_LE(findOverlayStatistics(webView).receivedTextIndicatorCount - receivedCountBefore, 1u);
}

TEST_P(FindInteractionOverlay, StepThroughFramesKeepsOverlayStatic)
{
    OverlayPage page { FindTestFixtures::wrappedMatchInMainAndChildFrame(), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    page.find().didBeginTextSearchOperation();
    auto ranges { decorateEveryMatch(page.find(), @"matching text") };
    ASSERT_EQ([ranges count], 3u);
    Vector<CGRect> matches { matchRect(webView, { }, @"matching text", 0), matchRect(webView, { 0 }, @"matching text", 0), matchRect(webView, { 0 }, @"matching text", 1) };
    Vector<CGPoint> firstLineCenters { firstLineCenter(webView, { }, @"matching text", 0), firstLineCenter(webView, { 0 }, @"matching text", 0), firstLineCenter(webView, { 0 }, @"matching text", 1) };
    page.find().decorateFoundTextRange([ranges objectAtIndex:0], UITextSearchFoundTextStyleHighlighted);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    ASSERT_TRUE(Util::waitFor([&] {
        return textIndicatorRectContainsCenterOf(webView, matches[0]);
    }));
    auto before { findOverlayStatistics(webView) };
    EXPECT_GT(before.paintedTiles, 0u);

    Vector<String> animationKeys;
    bool containerWasHidden { false };
    auto sample { [&animationKeys, &containerWasHidden, webView] {
        for (NSString *key in [webView _layerForFindOverlay].animationKeys)
            animationKeys.append(key);
        auto layers { findOverlayLayerStates(webView) };
        if (layers.size() != 1 || layers[0].opacity != 1) {
            containerWasHidden = true;
            return;
        }
        animationKeys.appendVector(layers[0].animationKeys);
    } };
    NSUInteger highlighted { 0 };
    for (NSUInteger next : { 1u, 2u, 0u, 1u }) {
        page.find().decorateFoundTextRange([ranges objectAtIndex:highlighted], UITextSearchFoundTextStyleFound);
        page.find().decorateFoundTextRange([ranges objectAtIndex:next], UITextSearchFoundTextStyleHighlighted);
        highlighted = next;
        EXPECT_TRUE(Util::waitFor([&] {
            sample();
            return textIndicatorRectContainsCenterOf(webView, matches[next]);
        })) << "match " << next;
        findOverlayStatistics(webView);
        sample();
        for (NSUInteger other = 0; other < matches.size(); ++other) {
            if (other != next)
                EXPECT_TRUE(hasHoleAt(webView, firstLineCenters[other])) << "match " << other << " at step " << next;
        }
    }
    EXPECT_TRUE(animationKeys.isEmpty()) << (animationKeys.isEmpty() ? String { } : animationKeys[0]);
    EXPECT_FALSE(containerWasHidden);
    auto after { findOverlayStatistics(webView) };
    EXPECT_EQ(after.paintCount, before.paintCount);
    EXPECT_GE(after.textIndicatorPaintCount - before.textIndicatorPaintCount, 4u);
}

TEST_P(FindInteractionOverlayWithSiteIsolation, HighlightedMatchStepsBetweenRootFramesOfOneProcess)
{
    OverlayPage page { FindTestFixtures::nestedABAWithViewport(), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_TRUE(hasOwnProcess(webView, { 0 }));
    ASSERT_EQ(processIdentifier(webView, { 0, 0 }), processIdentifier(webView, { }));
    page.find().didBeginTextSearchOperation();
    auto ranges { decorateEveryMatch(page.find(), @"hello") };
    ASSERT_EQ([ranges count], 3u);
    Vector<CGRect> matches { matchRect(webView, { }, @"hello", 0), matchRect(webView, { 0 }, @"hello", 0), matchRect(webView, { 0, 0 }, @"hello", 0) };

    // The order of the ranges is not the order of the frames, so the first steps find the frame of each range.
    std::optional<NSUInteger> highlightedRange;
    std::optional<size_t> highlightedFrame;
    std::array<std::optional<NSUInteger>, 3> rangeOfFrame;
    for (NSUInteger range = 0; range < [ranges count]; ++range) {
        if (highlightedRange)
            page.find().decorateFoundTextRange([ranges objectAtIndex:*highlightedRange], UITextSearchFoundTextStyleFound);
        page.find().decorateFoundTextRange([ranges objectAtIndex:range], UITextSearchFoundTextStyleHighlighted);
        highlightedRange = range;
        if (!range)
            ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
        std::optional<size_t> frame;
        Util::waitFor([&] {
            for (size_t index = 0; index < matches.size(); ++index) {
                if (index != highlightedFrame && textIndicatorRectContainsCenterOf(webView, matches[index]))
                    frame = index;
            }
            return frame.has_value();
        });
        ASSERT_TRUE(frame) << "range " << range << ": the text indicator is at " << rectDescription([webView _findOverlayTextIndicatorRectForTesting]) << ", the matches at " << rectDescription(matches[0]) << ", " << rectDescription(matches[1]) << " and " << rectDescription(matches[2]);
        rangeOfFrame[*frame] = range;
        highlightedFrame = frame;
    }
    ASSERT_TRUE(rangeOfFrame[0] && rangeOfFrame[2]);

    // With site isolation, the main frame and the grandchild frame are two root frames in one process, and either one can commit first.
    // As UIKit does for Find Next, both decorations reach the web process before its next rendering update.
    auto highlight { [&ranges, &highlightedRange, &rangeOfFrame, &matches, webView](size_t frame) {
        if (highlightedRange)
            [webView decorateFoundTextRange:[ranges objectAtIndex:*highlightedRange] inDocument:nil usingStyle:UITextSearchFoundTextStyleFound];
        [webView decorateFoundTextRange:[ranges objectAtIndex:*rangeOfFrame[frame]] inDocument:nil usingStyle:UITextSearchFoundTextStyleHighlighted];
        highlightedRange = rangeOfFrame[frame];
        return Util::waitFor([&] {
            return textIndicatorRectContainsCenterOf(webView, matches[frame]);
        });
    } };
    auto clearHighlight { [&ranges, &highlightedRange, webView] {
        [webView decorateFoundTextRange:[ranges objectAtIndex:*std::exchange(highlightedRange, std::nullopt)] inDocument:nil usingStyle:UITextSearchFoundTextStyleFound];
        return Util::waitFor([&] {
            return CGRectIsNull([webView _findOverlayTextIndicatorRectForTesting]) && !textIndicatorLayerCount(webView);
        });
    } };

    EXPECT_TRUE(highlight(0)) << "the main frame's match";
    EXPECT_TRUE(highlight(2)) << "the grandchild frame's match";
    EXPECT_TRUE(highlight(0)) << "the main frame's match again";
    EXPECT_TRUE(clearHighlight()) << "the text indicator is at " << rectDescription([webView _findOverlayTextIndicatorRectForTesting]) << " after the main frame's match is cleared";
    EXPECT_TRUE(highlight(0)) << "the main frame's match after the clear";
    EXPECT_TRUE(highlight(2)) << "the grandchild frame's match after the clear";
    EXPECT_TRUE(clearHighlight()) << "the text indicator is at " << rectDescription([webView _findOverlayTextIndicatorRectForTesting]) << " after the grandchild frame's match is cleared";
}

TEST_P(FindInteractionOverlayWithSiteIsolation, ZoomedInHighlightedMatchPaintsOnlyTileCoverage)
{
    OverlayPage page { FindTestFixtures::singleFrame(makeString(FindTestFixtures::wrappedMatchStyle, "<p style='left: 20px; top: 40px; white-space: nowrap'>abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij</p>"_s)), GetParam() };
    RetainPtr webView { page.webView() };
    zoomAtTopLeft(webView, 4);
    page.beginFindSessionAndHighlightMatch(@"abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij", 1, 0);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    double matchWidth { [[webView objectByEvaluatingJavaScript:@"document.querySelector('p').getBoundingClientRect().width"] doubleValue] };
    ASSERT_GT(matchWidth, 700);
    ASSERT_TRUE(Util::waitFor([&] {
        return textIndicatorLayerCount(webView) == 1 && !CGRectIsNull([webView _findOverlayTextIndicatorRectForTesting]);
    }));
    EXPECT_GE(findOverlayStatistics(webView).textIndicatorPaintCount, 1u);

    // The view shows the start of the match, and the text indicator's TileController paints only the part of the match in its tile coverage.
    CGRect paintedRect { paintedTextIndicatorRect(webView) };
    EXPECT_LE(CGRectGetMinX(paintedRect), 20);
    EXPECT_LT(CGRectGetWidth(paintedRect), matchWidth * 0.75) << "the text indicator tiles with contents cover " << rectDescription(paintedRect) << " of the text indicator at " << rectDescription([webView _findOverlayTextIndicatorRectForTesting]);
}

TEST_P(FindInteractionOverlayWithSiteIsolation, FirstFindFadesInWithHighlightedMatch)
{
    OverlayPage page { FindTestFixtures::singleFrame(FindTestFixtures::wrappedMatchPage()), GetParam() };
    RetainPtr webView { page.webView() };
    auto ranges { page.find().performTextSearch(@"matching text") };
    ASSERT_EQ([ranges count], 2u);
    // The stopped process handles the find overlay's request and the decorations together, so the first commit of the find
    // overlay has the match rects and the text indicator.
    {
        StoppedProcess stoppedProcess { [webView _webProcessIdentifier] };
        [webView didBeginTextSearchOperation];
        for (UITextRange *range in ranges.get())
            [webView decorateFoundTextRange:range inDocument:nil usingStyle:UITextSearchFoundTextStyleFound];
        [webView decorateFoundTextRange:[ranges firstObject] inDocument:nil usingStyle:UITextSearchFoundTextStyleHighlighted];
    }

    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    auto statistics { findOverlayStatistics(webView) };
    EXPECT_TRUE(statistics.textIndicatorWasPaintedAtFadeIn) << statistics.receivedTextIndicatorCount << " text indicators received, " << statistics.textIndicatorPaintCount << " painted, " << (statistics.visibleTilesWerePaintedAtFadeIn ? "visible tiles painted" : "visible tiles not painted") << " at the fade in";
}

TEST_P(FindInteractionOverlay, DefaultConfigurationUsesUIProcessOverlayOnlyWithSiteIsolation)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), { .findOverlayInUIProcess = std::nullopt } };
    RetainPtr webView { pages.testedWebView() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 4);

    pages.expectMatchesReference({ background("main frame"_s, mainDimPoint) });
    if (GetParam() == SiteIsolation::On) {
        EXPECT_TRUE(Util::waitFor([&] {
            return [[webView _findMatchRectsByFrameForTesting] count] == 2;
        }));
    } else {
        [webView waitForNextPresentationUpdate];
        EXPECT_EQ([[webView _findMatchRectsByFrameForTesting] count], 0u);
    }
    EXPECT_EQ(findOverlayLayerStates(webView).size(), GetParam() == SiteIsolation::On ? 1u : 0u);
}

#endif // HAVE(UIFINDINTERACTION)

class FindControllerOverlay : public FindInteractionOverlay {
protected:
    class PagePairFindTester {
        WTF_MAKE_NONCOPYABLE(PagePairFindTester);
    public:
        explicit PagePairFindTester(const PagePair& pages)
            : m_reference { pages.referenceWebView() }
            , m_tested { pages.testedWebView() }
        {
        }

        unsigned findString(NSString *query, _WKFindOptions options = safariFindOptions)
        {
            auto referenceResult { m_reference.findString(query, options) };
            auto testedResult { m_tested.findString(query, options) };
            EXPECT_TRUE(referenceResult.found);
            EXPECT_EQ(testedResult.found, referenceResult.found);
            EXPECT_EQ(testedResult.matchCount, referenceResult.matchCount);
            EXPECT_EQ(testedResult.matchIndex, referenceResult.matchIndex);
            return referenceResult.matchCount;
        }

        void hideFindUI()
        {
            m_reference.hideFindUI();
            m_tested.hideFindUI();
        }

    private:
        PrivateFindSPITester m_reference;
        PrivateFindSPITester m_tested;
    };

    static std::optional<FindOverlayLayerState> findControllerFindOverlayLayer(TestWKWebView *webView)
    {
        for (auto& layer : findOverlayLayerStates(webView)) {
            if (layer.isInMainFrameContentRoot)
                return layer;
        }
        return std::nullopt;
    }

    static bool waitForFindControllerFindOverlayToFadeIn(TestWKWebView *webView)
    {
        return Util::waitFor([&] {
            auto layer { findControllerFindOverlayLayer(webView) };
            return layer && findOverlayHasFadedIn(*layer);
        });
    }

    // The container view of a find session is in the view of WKWebView's layer for the find overlay.
    static RetainPtr<UIView> findControllerFindOverlayContainerView(TestWKWebView *webView)
    {
#if HAVE(UIFINDINTERACTION)
        RetainPtr layerForFindOverlay { [webView _layerForFindOverlay] };
#endif
        for (auto& layer : findOverlayContainerLayers(webView)) {
            RetainPtr containerView { dynamic_objc_cast<UIView>([layer superlayer].delegate) };
#if HAVE(UIFINDINTERACTION)
            if (containerView && [containerView superview].layer != layerForFindOverlay)
                return containerView;
#else
            if (containerView)
                return containerView;
#endif
        }
        return nil;
    }

    static void setFindOverlayContainerSpeed(TestWKWebView *webView, float speed)
    {
        for (auto& layer : findOverlayContainerLayers(webView))
            [layer setSpeed:speed];
    }

    static unsigned findControllerTextIndicatorLayerCount(TestWKWebView *webView)
    {
        auto layer { findControllerFindOverlayLayer(webView) };
        return layer ? layer->textIndicatorLayerCount : 0;
    }

#if HAVE(UIFINDINTERACTION)
    static void clickAt(TestWKWebView *webView, CGPoint point)
    {
        MouseEventTestHarness mouse { webView };
        mouse.mouseMove(point.x, point.y);
        mouse.mouseDown();
        mouse.mouseUp();
        [webView waitForPendingMouseEvents];
    }
#endif

    void checkDocumentOverlayWithFindControllerFind(DocumentOverlayInstallOrder);
};

INSTANTIATE_TEST_SUITE_P(FindInPage, FindControllerOverlay, testing::Values(SiteIsolation::Off, SiteIsolation::On), [](auto& info) {
    return std::string { info.param == SiteIsolation::On ? "SiteIsolation" : "NoSiteIsolation" };
});

class FindControllerOverlayWithSiteIsolation : public FindControllerOverlay { };

INSTANTIATE_TEST_SUITE_P(FindInPage, FindControllerOverlayWithSiteIsolation, testing::Values(SiteIsolation::On), [](auto&) {
    return std::string { "SiteIsolation" };
});

TEST_P(FindControllerOverlay, ShowOverlayFindHasHolesForCrossSiteFrame)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.captureBeforeFind();
    PagePairFindTester find { pages };
    EXPECT_EQ(find.findString(@"hello"), 4u);
    pages.expectMatchesReferenceAfterFind({
        pages.hole("first child frame match"_s, { 0 }, @"hello", 0),
        pages.hole("second main frame match"_s, { }, @"hello", 1),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

TEST_P(FindControllerOverlayWithSiteIsolation, MatchesOnlyInCrossSiteFrameDimPage)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("nothing"_s, "hello"_s), GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.captureBeforeFind();
    PagePairFindTester find { pages };
    EXPECT_EQ(find.findString(@"hello"), 2u);
    pages.expectMatchesReferenceAfterFind({
        pages.hole("second child frame match"_s, { 0 }, @"hello", 1),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

void FindControllerOverlay::checkDocumentOverlayWithFindControllerFind(DocumentOverlayInstallOrder installOrder)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), { .withInternals = true } };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    if (installOrder == DocumentOverlayInstallOrder::BeforeFind)
        pages.installMockDocumentOverlay();
    pages.captureBeforeFind();
    PagePairFindTester find { pages };
    EXPECT_EQ(find.findString(@"hello"), 4u);
    if (installOrder == DocumentOverlayInstallOrder::AfterFind)
        pages.installMockDocumentOverlay();

    // The main frame's matches are under the document overlay's stroke, and the find selects the first match of the page.
    pages.expectMatchesReferenceAfterFind({
        pages.hole("child frame match"_s, { 0 }, @"hello", 0),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
    auto layer { findControllerFindOverlayLayer(pages.testedWebView()) };
    ASSERT_TRUE(layer) << "no find overlay container in the main frame's root contents view";
    EXPECT_TRUE(layer->containerViewIsRightBelowDocumentOverlayRoot);
    EXPECT_FALSE(layer->containerViewIsUserInteractionEnabled);
    EXPECT_TRUE(layer->containerViewHidesAccessibilityElements);
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        auto stroke { compositeLayerTree(pages.testedWebView()).meanColorInRect(documentOverlayStrokeRect) };
        return stroke.green - stroke.red > 150;
    })) << "the tested web view shows no undimmed document overlay stroke";
    auto testedStroke { compositeLayerTree(pages.testedWebView()).meanColorInRect(documentOverlayStrokeRect) };
    auto referenceStroke { compositeLayerTree(pages.referenceWebView()).meanColorInRect(documentOverlayStrokeRect) };

    find.hideFindUI();
    CGRect pageRect { background("main frame"_s, mainDimPoint).rect };
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        if (!findOverlayLayerStates(pages.testedWebView()).isEmpty())
            return false;
        auto tested { compositeLayerTree(pages.testedWebView()).meanColorInRect(pageRect) };
        return largestChannelDifference(tested, compositeLayerTree(pages.referenceWebView()).meanColorInRect(pageRect)) <= 2 && largestChannelDifference(tested, dimmed(tested)) > 30;
    })) << "the find overlay stays after the find UI is hidden";
    auto testedStrokeWithoutFind { compositeLayerTree(pages.testedWebView()).meanColorInRect(documentOverlayStrokeRect) };
    auto referenceStrokeWithoutFind { compositeLayerTree(pages.referenceWebView()).meanColorInRect(documentOverlayStrokeRect) };
    EXPECT_GT(testedStrokeWithoutFind.green - testedStrokeWithoutFind.red, 150) << "the sample is not on the document overlay's stroke: " << colorDescription(testedStrokeWithoutFind);
    EXPECT_LE(largestChannelDifference(testedStroke, testedStrokeWithoutFind), 3) << "the find overlay dims the document overlay: " << colorDescription(testedStroke) << ", without the find " << colorDescription(testedStrokeWithoutFind);
    // Without site isolation, the find overlay dims only the document overlays installed before the find.
    auto expectedReferenceStroke { installOrder == DocumentOverlayInstallOrder::BeforeFind ? dimmed(referenceStrokeWithoutFind) : referenceStrokeWithoutFind };
    EXPECT_LE(largestChannelDifference(referenceStroke, expectedReferenceStroke), 3) << "the reference: " << colorDescription(referenceStroke) << ", without the find " << colorDescription(referenceStrokeWithoutFind);
}

TEST_P(FindControllerOverlay, DocumentOverlayInstalledAfterFindIsNotDimmed)
{
    checkDocumentOverlayWithFindControllerFind(DocumentOverlayInstallOrder::AfterFind);
}

TEST_P(FindControllerOverlay, DocumentOverlayInstalledBeforeFindIsNotDimmed)
{
    checkDocumentOverlayWithFindControllerFind(DocumentOverlayInstallOrder::BeforeFind);
}

#if HAVE(UIFINDINTERACTION)
TEST_P(FindControllerOverlay, MouseDownDuringShowOverlayFindClearsHighlightsInEveryFrame)
{
    FindTestPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configurationForLayerTreeComposite(configurationWithFindOverlayInUIProcess(configurationWithInternals())) };
    RetainPtr webView { page.webView() };
    EXPECT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    countMouseEvents(webView, frameInfo(webView, { 0 }));
    PrivateFindSPITester find { webView };
    EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchCount, 4u);
    ASSERT_TRUE(waitForFindControllerFindOverlayToFadeIn(webView)) << "no find overlay container in the main frame's root contents view";
    EXPECT_EQ(textMatchMarkerCountInFrame(webView, frameInfo(webView, { })), 2u);
    EXPECT_EQ(textMatchMarkerCountInFrame(webView, frameInfo(webView, { 0 })), 2u);

    clickAt(webView, childDimPoint);
    ASSERT_TRUE(Util::waitFor([&] {
        return !textMatchMarkerCountInFrame(webView, frameInfo(webView, { })) && !textMatchMarkerCountInFrame(webView, frameInfo(webView, { 0 }));
    })) << "TextMatch markers " << textMatchMarkerCountInFrame(webView, frameInfo(webView, { })) << " and " << textMatchMarkerCountInFrame(webView, frameInfo(webView, { 0 })) << " stay after the press";
    EXPECT_TRUE(Util::waitFor([&] {
        return findOverlayLayerStates(webView).isEmpty();
    }));
    EXPECT_EQ(mouseDownEventCount(webView, frameInfo(webView, { 0 })), 1);
}

TEST_P(FindControllerOverlay, FindControllerFindDuringFindSessionKeepsItsOwnOverlay)
{
    OverlayPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello world"_s), GetParam() };
    RetainPtr webView { page.webView() };
    EXPECT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    page.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

    PrivateFindSPITester find { webView };
    EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchCount, 4u);
    EXPECT_TRUE(waitForFindControllerFindOverlayToFadeIn(webView)) << "no find overlay container for the find in the main frame's root contents view";
    EXPECT_EQ(findOverlayLayerStates(webView).size(), 2u);

    find.hideFindUI();
    EXPECT_TRUE(Util::waitFor([&] {
        return !findControllerFindOverlayLayer(webView);
    }));
    auto layers { findOverlayLayerStates(webView) };
    ASSERT_EQ(layers.size(), 1u);
    EXPECT_TRUE(isFramedByLayerForFindOverlay(layers[0]));
    EXPECT_EQ(layers[0].presentationOpacity, 1);
    RetainPtr layerForFindOverlay { [webView _layerForFindOverlay] };
    ASSERT_TRUE(layerForFindOverlay);
    EXPECT_EQ([layerForFindOverlay opacity], 1);
    EXPECT_FALSE([layerForFindOverlay animationForKey:@"findOverlayFadeOut"]);

    // FindController::hideFindUI() also removes the find session's TextMatch markers. Matches of another query show whether the
    // find session's find overlay still draws new match rects.
    EXPECT_EQ([clearAndDecorateEveryMatch(page.find(), @"world") count], 2u);
    CGRect childFrameMatchRect { matchRect(webView, { 0 }, @"world", 0) };
    CGRect mainFrameMatchRect { matchRect(webView, { }, @"hello", 0) };
    EXPECT_TRUE(expectShowsHolesAndBackground(webView, {
        holeAround("first child frame match of the second query"_s, CGPointMake(CGRectGetMidX(childFrameMatchRect), CGRectGetMidY(childFrameMatchRect))),
        background("main frame where its match was"_s, CGPointMake(CGRectGetMidX(mainFrameMatchRect), CGRectGetMidY(mainFrameMatchRect))),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    }, "the find session's find overlay"_s));
}

TEST_P(FindControllerOverlay, FindSessionEndKeepsFindControllerOverlay)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.captureBeforeFind();
    PagePairFindTester find { pages };
    EXPECT_EQ(find.findString(@"hello"), 4u);
    EXPECT_TRUE(waitForFindControllerFindOverlayToFadeIn(pages.testedWebView())) << "no find overlay container for the find in the main frame's root contents view";

    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(pages.testedWebView()));
    pages.forEachWebView([](TestWKWebView *, FindInteractionTester& find) {
        find.didEndTextSearchOperation();
    });

    // The find session's container is removed with the reply that removes WKWebView's layer for the find overlay.
    EXPECT_TRUE(waitForFindOverlayLayer(pages.testedWebView(), [](const FindOverlayLayerState& layer) {
        return layer.isInMainFrameContentRoot;
    }));
    auto layers { findOverlayLayerStates(pages.testedWebView()) };
    ASSERT_EQ(layers.size(), 1u);
    EXPECT_TRUE(layers[0].isInMainFrameContentRoot);
    EXPECT_EQ(layers[0].opacity, 1);
    EXPECT_FALSE(layers[0].opacityAnimation);
    pages.expectMatchesReferenceAfterFind({
        pages.hole("first child frame match"_s, { 0 }, @"hello", 0),
        pages.hole("second main frame match"_s, { }, @"hello", 1),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

TEST_P(FindControllerOverlay, CountWithoutOverlayDuringFindSessionClearsMatchRects)
{
    OverlayPage page { FindTestFixtures::nestedABA(), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    Vector<uint64_t> rootFrameIDs { frameIdentifier(frameInfo(webView, { })) };
    if (GetParam() == SiteIsolation::On) {
        rootFrameIDs.append(frameIdentifier(frameInfo(webView, { 0 })));
        rootFrameIDs.append(frameIdentifier(frameInfo(webView, { 0, 0 })));
    }
    page.beginFindSessionAndDecorateEveryMatch(@"hello", 3);
    for (auto rootFrameID : rootFrameIDs) {
        ASSERT_TRUE(Util::waitFor([&] {
            return !findMatchRects(webView, rootFrameID).isEmpty();
        })) << "no match rects for root frame " << rootFrameID;
    }

    PrivateFindSPITester find { webView };
    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 3u);
    waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        return std::ranges::all_of(rootFrameIDs, [&](auto rootFrameID) {
            return findMatchRects(webView, rootFrameID).isEmpty();
        });
    });
    for (auto rootFrameID : rootFrameIDs)
        EXPECT_EQ(findMatchRects(webView, rootFrameID).size(), 0u) << "root frame " << rootFrameID;
}
#endif

TEST_P(FindControllerOverlay, CloseDuringFadeReleasesOverlay)
{
    std::optional<FindTestPage> page;
    page.emplace(FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configurationForLayerTreeComposite(configurationWithFindOverlayInUIProcess()));
    EXPECT_EQ(hasOwnProcess(page->webView(), { 0 }), GetParam() == SiteIsolation::On);
    std::optional<PrivateFindSPITester> find;
    find.emplace(page->webView());
    RetainPtr<NSHashTable<CALayer *>> overlayLayers;
    // The layer reads autorelease objects that hold the find overlay's views, so every read happens in this pool.
    @autoreleasepool {
        RetainPtr webView { page->webView() };
        EXPECT_EQ(find->findString(@"hello", safariFindOptions).matchCount, 4u);
        ASSERT_TRUE(waitForFindControllerFindOverlayToFadeIn(webView)) << "no find overlay container in the main frame's root contents view";
        RetainPtr containerView { findControllerFindOverlayContainerView(webView) };
        ASSERT_TRUE(containerView);
        find->hideFindUI();
        EXPECT_TRUE(Util::waitFor([&] {
            return findOverlayLayerStates(webView).isEmpty();
        }));
        EXPECT_FALSE([containerView superview]);
        containerView = nil;

        EXPECT_EQ(find->findString(@"hello", safariFindOptions).matchCount, 4u);
        ASSERT_TRUE(waitForFindControllerFindOverlayToFadeIn(webView));
        [webView _hideFindUI];
        setFindOverlayContainerSpeed(webView, 0);
        overlayLayers = findOverlayLayersHeldWeakly(webView);
        [webView _close];
        find = std::nullopt;
        page = std::nullopt;
    }
    Util::spinRunLoop();
    EXPECT_TRUE(Util::waitFor([&] {
        return !liveLayerCount(overlayLayers);
    }));
}

TEST_P(FindControllerOverlayWithSiteIsolation, MainFrameScrollWithoutCommitShowsHolesOfNewlyVisibleMatches)
{
    static constexpr unsigned matchCount { 24 };
    FindTestPage page { pageWithMatchEvery100Points(matchCount), GetParam(), configurationForLayerTreeComposite(configurationWithFindOverlayInUIProcess()) };
    RetainPtr webView { page.webView() };
    PrivateFindSPITester find { webView };
    EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchCount, matchCount);
    ASSERT_TRUE(waitForFindControllerFindOverlayToFadeIn(webView)) << "no find overlay container in the main frame's root contents view";
    [webView waitForNextPresentationUpdate];

    CGFloat scrollY { 2 * CGRectGetHeight([webView bounds]) };
    StoppedProcess stoppedMainFrameProcess { [webView _webProcessIdentifier] };
    [[webView scrollView] setContentOffset:CGPointMake(0, scrollY)];
    [CATransaction flush];
    // Outside the painted tiles, the find overlay is plain dimming, so only the holes show that new tiles were painted.
    auto newlyVisibleMatch { [scrollY](unsigned index) {
        return holeAround(makeString("match "_s, index), CGPointMake(30, topOfMatchEvery100Points(index) + 10 - scrollY));
    } };
    EXPECT_TRUE(expectShowsHolesAndBackground(webView, { newlyVisibleMatch(12), newlyVisibleMatch(15), background("main frame"_s, mainDimPoint) }, "the tested"_s));
}

TEST_P(FindControllerOverlay, ShowOverlayFindInstallsNoWebProcessOverlay)
{
    static constexpr auto findOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsDetermineMatchIndex | _WKFindOptionsShowOverlay) };
    FindTestPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), configurationForLayerTreeComposite(configurationWithFindOverlayInUIProcess(configurationWithInternals())) };
    RetainPtr webView { page.webView() };
    EXPECT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    int mainFrameProcessOverlayCountBefore { pageOverlayCountInProcessOfFrame(webView, { }) };
    int childFrameProcessOverlayCountBefore { pageOverlayCountInProcessOfFrame(webView, { 0 }) };
    PrivateFindSPITester find { webView };
    EXPECT_EQ(find.findString(@"hello", findOptions).matchCount, 4u);
    EXPECT_TRUE(waitForFindControllerFindOverlayToFadeIn(webView)) << "no find overlay container in the main frame's root contents view";
    EXPECT_EQ(pageOverlayCountInProcessOfFrame(webView, { }) - mainFrameProcessOverlayCountBefore, 0);
    EXPECT_EQ(pageOverlayCountInProcessOfFrame(webView, { 0 }) - childFrameProcessOverlayCountBefore, 0);

    EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchIndex, 1);
    EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchIndex, 2);
    EXPECT_TRUE(Util::waitFor([&] {
        return findControllerTextIndicatorLayerCount(webView) == 1;
    })) << "no find indicator in the find overlay";
    EXPECT_EQ(pageOverlayCountInProcessOfFrame(webView, { }) - mainFrameProcessOverlayCountBefore, 0);
    EXPECT_EQ(pageOverlayCountInProcessOfFrame(webView, { 0 }) - childFrameProcessOverlayCountBefore, 0);
}

// zoomAtTopLeft() does not reliably change the zoom scale on tvOS and watchOS.
#if !PLATFORM(APPLETV) && !PLATFORM(WATCHOS)
TEST_P(FindControllerOverlayWithSiteIsolation, SmallDocumentIsTiledUnderMagnification2MatchesWebProcessPainter)
{
    PagePair pages { FindTestFixtures::singleFrame(FindTestFixtures::smallDocumentMarkup(1000, 700)), GetParam(), { .deviceScale = 2, .acceleratedDrawing = false } };
    for (TestWKWebView *webView : { pages.referenceWebView(), pages.testedWebView() })
        zoomAtTopLeft(webView, 2);
    pages.captureBeforeFind();
    PagePairFindTester find { pages };
    EXPECT_EQ(find.findString(@"hello", overlayFindOptions), 48u);
    pages.expectRegionMatchesReferenceAfterFind(CGRectMake(100, 180, 400, 290), 2, {
        pages.hole("second match"_s, { }, @"hello", 1),
        pages.hole("first match of the third line"_s, { }, @"hello", 4),
        background("page"_s, mainDimPoint),
    });
}
#endif

TEST_P(FindControllerOverlay, FindIndicatorDrawsAboveDocumentOverlayAsWithoutSiteIsolation)
{
    for (auto installOrder : { DocumentOverlayInstallOrder::BeforeFind, DocumentOverlayInstallOrder::AfterFind }) {
        SCOPED_TRACE(installOrder == DocumentOverlayInstallOrder::BeforeFind ? "document overlay installed before the find" : "document overlay installed after the find");
        PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "nothing"_s), GetParam(), { .withInternals = true } };
        pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
        if (installOrder == DocumentOverlayInstallOrder::BeforeFind)
            pages.installMockDocumentOverlay();
        pages.captureBeforeFind();
        PagePairFindTester find { pages };
        EXPECT_EQ(find.findString(@"hello"), 2u);
        // The second find selects the main frame's second match. The document overlay's stroke crosses that match.
        EXPECT_EQ(find.findString(@"hello"), 2u);
        if (installOrder == DocumentOverlayInstallOrder::AfterFind)
            pages.installMockDocumentOverlay();

        auto samples { oneLineHighlightSamples(pages.referenceWebView(), { }, @"hello", 1) };
        // The corner of the highlight shows the find overlays under the highlight.
        EXPECT_TRUE(samples.removeFirstMatching([](auto& sample) {
            return sample.description == "top left corner of the highlight"_s;
        }));
        CGRect match { matchRect(pages.referenceWebView(), { }, @"hello", 1) };
        samples.append({ "text of the highlighted match under the document overlay's stroke"_s, CGRectMake(42, CGRectGetMinY(match) + 2, 16, CGRectGetHeight(match) - 4) });
        pages.expectHighlightSamplesMatchReference(samples);
        auto layer { findControllerFindOverlayLayer(pages.testedWebView()) };
        ASSERT_TRUE(layer) << "no find overlay container in the main frame's root contents view";
        EXPECT_EQ(layer->textIndicatorLayerCount, 1u);
        EXPECT_TRUE(layer->textIndicatorIsInLastSubviewOfMainFrameContentRoot);
        if (HasFailure())
            return;
    }
}

TEST_P(FindControllerOverlay, ShowOverlayFindIndicatorMovesBetweenProcessesAsWithoutSiteIsolation)
{
    PagePair pages { FindTestFixtures::wrappedMatchInMainAndChildFrame(), GetParam() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.captureBeforeFind();
    auto mainFrameMatch { pages.hole("main frame match"_s, { }, @"matching", 0) };
    auto childFrameWrappedMatch { pages.hole("child frame match that wraps"_s, { 0 }, @"matching", 0) };
    auto childFrameOneLineMatch { pages.hole("child frame match on one line"_s, { 0 }, @"matching", 1) };
    struct Step {
        ASCIILiteral description;
        Vector<HighlightSample> findIndicatorSamples;
        Vector<Sample> otherMatches;
    };
    Vector<Step> steps {
        { "main frame match"_s, wrappedMatchHighlightSamples(pages.referenceWebView(), { }), { childFrameWrappedMatch, childFrameOneLineMatch } },
        { "child frame match that wraps"_s, wrappedMatchHighlightSamples(pages.referenceWebView(), { 0 }), { mainFrameMatch, childFrameOneLineMatch } },
        { "child frame match on one line"_s, oneLineHighlightSamples(pages.referenceWebView(), { 0 }, @"matching text", 1), { mainFrameMatch, childFrameWrappedMatch } },
        { "main frame match after the find wraps"_s, wrappedMatchHighlightSamples(pages.referenceWebView(), { }), { childFrameWrappedMatch, childFrameOneLineMatch } },
    };
    PagePairFindTester find { pages };
    for (auto& step : steps) {
        SCOPED_TRACE(step.description.characters());
        EXPECT_EQ(find.findString(@"matching text"), 3u);
        auto samples { step.otherMatches };
        samples.appendList({ background("main frame"_s, mainDimPoint), background("child frame"_s, childDimPoint) });
        pages.expectMatchesReferenceAfterFind(samples);
        pages.expectHighlightSamplesMatchReference(step.findIndicatorSamples, String { step.description });
        if (HasFailure())
            return;
    }
}

// A find without _WKFindOptionsShowOverlay hides the find overlay without dismissing the find.
TEST_P(FindControllerOverlay, HidingFindOverlayRemovesFindIndicatorBeforeFadeEnds)
{
    static constexpr auto findIndicatorWithoutOverlayOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowFindIndicator) };
    FindTestPage page { FindTestFixtures::mainAndChildFrame("nothing"_s, "hello"_s), GetParam(), configurationForLayerTreeComposite(configurationWithFindOverlayInUIProcess()) };
    RetainPtr webView { page.webView() };
    EXPECT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    PrivateFindSPITester find { webView };
    EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchCount, 2u);
    ASSERT_TRUE(waitForFindControllerFindOverlayToFadeIn(webView));
    ASSERT_TRUE(Util::waitFor([&] {
        return findControllerTextIndicatorLayerCount(webView) == 1;
    })) << "no find indicator in the find overlay";

    // While the process of the match is stopped, only the UI process can remove the find indicator.
    {
        StoppedProcess stoppedProcess { processIdentifier(webView, { 0 }) };
        [webView _findString:@"hello" options:findIndicatorWithoutOverlayOptions maxCount:1000];
        setFindOverlayContainerSpeed(webView, 0);
        auto layer { findControllerFindOverlayLayer(webView) };
        EXPECT_TRUE(layer) << "the find overlay left before its fade out";
        if (layer) {
            EXPECT_TRUE(layer->opacityAnimation);
            EXPECT_EQ(layer->textIndicatorLayerCount, 0u);
        }
        setFindOverlayContainerSpeed(webView, 1);
    }
    EXPECT_TRUE(Util::waitFor([&] {
        return !findControllerFindOverlayLayer(webView);
    }));
}

#if HAVE(UIFINDINTERACTION)
TEST_P(FindControllerOverlay, FindControllerDismissDoesNotClearFindSessionHighlightedMatch)
{
    OverlayPage page { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    page.beginFindSessionAndHighlightMatch(@"hello", 4, 2);
    CGRect highlightedMatch { matchRect(webView, { 0 }, @"hello", 0) };
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));
    ASSERT_TRUE(Util::waitFor([&] {
        return textIndicatorRectContainsCenterOf(webView, highlightedMatch);
    })) << "no highlighted match in the find session's find overlay";

    PrivateFindSPITester find { webView };
    EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchCount, 4u);
    EXPECT_TRUE(waitForFindControllerFindOverlayToFadeIn(webView));
    [webView waitForNextPresentationUpdate];
    auto samples { oneLineHighlightSamples(webView, { 0 }, @"hello") };
    // The corner of the highlight shows the find overlays under the highlight.
    EXPECT_TRUE(samples.removeFirstMatching([](auto& sample) {
        return sample.description == "top left corner of the highlight"_s;
    }));
    auto before { compositeLayerTree(webView) };

    // FindController::hideFindUI() also removes the find session's TextMatch markers, so read the find session's find overlay
    // while the process of the highlighted match cannot commit.
    StoppedProcess stoppedProcess { processIdentifier(webView, { 0 }) };
    [webView _hideFindUI];
    EXPECT_TRUE(textIndicatorRectContainsCenterOf(webView, highlightedMatch));
    EXPECT_TRUE(Util::waitFor([&] {
        return !findControllerFindOverlayLayer(webView);
    }));
    EXPECT_EQ(textIndicatorLayerCount(webView), 1u);
    auto after { compositeLayerTree(webView) };
    for (auto& sample : samples) {
        auto color { after.meanColorInRect(sample.rect) };
        auto colorBefore { before.meanColorInRect(sample.rect) };
        EXPECT_LE(largestChannelDifference(color, colorBefore), 3) << sample.description << " at " << rectDescription(sample.rect) << ": " << colorDescription(color) << ", before the dismissal " << colorDescription(colorBefore);
    }
}

TEST_P(FindControllerOverlay, MouseDownOvertakenByNewerRequestHidesFindIndicatorShownWithOverlay)
{
    FindTestPage page { FindTestFixtures::mainAndChildFrame("nothing"_s, "hello"_s), GetParam(), configurationForLayerTreeComposite(configurationWithFindOverlayInUIProcess(configurationWithInternals())) };
    RetainPtr webView { page.webView() };
    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    bool childFrameHasOwnProcess { hasOwnProcess(webView, { 0 }) };
    EXPECT_EQ(childFrameHasOwnProcess, GetParam() == SiteIsolation::On);
    int childFrameProcessOverlayCountBefore { pageOverlayCountInProcessOfFrame(webView, { 0 }) };
    PrivateFindSPITester find { webView };
    EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchCount, 2u);
    ASSERT_TRUE(waitForFindControllerFindOverlayToFadeIn(webView));
    ASSERT_TRUE(Util::waitFor([&] {
        return findControllerTextIndicatorLayerCount(webView) == 1;
    })) << "no find indicator in the find overlay";

    // WebPageProxy sends a mouse event only after the web process handles the previous one, so the move goes first.
    MouseEventTestHarness mouse { webView };
    mouse.mouseMove(mainDimPoint.x, mainDimPoint.y);
    [webView waitForPendingMouseEvents];

    // Reading the frame tree needs every process, so the process identifiers are read before any process stops.
    pid_t mainFrameProcessIdentifier { processIdentifier(webView, { }) };
    {
        std::optional<StoppedProcess> stoppedChildFrame;
        if (childFrameHasOwnProcess)
            stoppedChildFrame.emplace([childFrame _processIdentifier]);
        StoppedProcess stoppedMainFrame { mainFrameProcessIdentifier };
        mouse.mouseDown();
        mouse.mouseUp();
        [webView _countStringMatches:@"hello" options:countFindOptions maxCount:1000];
    }
    [webView waitForPendingMouseEvents];
    [webView objectByEvaluatingJavaScript:@"true" inFrame:childFrame];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ(pageOverlayCountInProcessOfFrame(webView, { 0 }) - childFrameProcessOverlayCountBefore, 0);
    EXPECT_EQ(findControllerTextIndicatorLayerCount(webView), 0u);
    auto layer { findControllerFindOverlayLayer(webView) };
    ASSERT_TRUE(layer) << "the press ended the newer request";
    EXPECT_EQ(layer->opacity, 1);
    EXPECT_FALSE(layer->opacityAnimation);
    EXPECT_EQ(textMatchMarkerCountInFrame(webView, childFrame), 2u);

    // A new TextIndicator of the hidden find indicator would reach the find overlay with the child frame's new match rects.
    uint64_t rootFrameOfMatchID { frameIdentifier(frameInfo(webView, childFrameHasOwnProcess ? Vector<unsigned> { 0 } : Vector<unsigned> { })) };
    unsigned receivedCountBefore { receivedFindOverlayDataCount(webView, rootFrameOfMatchID) };
    [webView objectByEvaluatingJavaScript:@"document.querySelectorAll('p').forEach(p => p.style.letterSpacing = '2px')" inFrame:childFrame];
    EXPECT_TRUE(Util::waitFor([&] {
        return receivedFindOverlayDataCount(webView, rootFrameOfMatchID) > receivedCountBefore;
    })) << "no layer tree commit with the child frame's new match rects";
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(findControllerTextIndicatorLayerCount(webView), 0u) << "the hidden find indicator came back";
}
#endif

// The main frame's process handles the dismissal and the new find before its next layer tree commit, so the new find indicator
// equals the find indicator sent before the dismissal.
TEST_P(FindControllerOverlayWithSiteIsolation, FindAfterHideFindUIShowsFindIndicatorAgain)
{
    FindTestPage page { FindTestFixtures::singleFrame(makeString(FindTestFixtures::matchStyle, "<p style='left: 20px; top: 20px'>hello</p>"_s)), GetParam(), configurationForLayerTreeComposite(configurationWithFindOverlayInUIProcess()) };
    RetainPtr webView { page.webView() };
    PrivateFindSPITester find { webView };
    EXPECT_EQ(find.findString(@"hello", safariFindOptions).matchCount, 1u);
    ASSERT_TRUE(Util::waitFor([&] {
        return findControllerTextIndicatorLayerCount(webView) == 1;
    })) << "no find indicator in the find overlay";

    {
        StoppedProcess stoppedMainFrame { processIdentifier(webView, { }) };
        [webView _hideFindUI];
        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    }
    EXPECT_TRUE(waitForFindControllerFindOverlayToFadeIn(webView));
    EXPECT_TRUE(Util::waitFor([&] {
        return findControllerTextIndicatorLayerCount(webView) == 1;
    })) << "the find indicator did not come back";
}

TEST_P(FindControllerOverlay, DefaultConfigurationUsesUIProcessOverlayOnlyWithSiteIsolation)
{
    PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), { .findOverlayInUIProcess = std::nullopt } };
    RetainPtr webView { pages.testedWebView() };
    pages.expectFramesHaveOwnProcessWithSiteIsolation(GetParam(), { { 0 } });
    pages.captureBeforeFind();
    PagePairFindTester find { pages };
    EXPECT_EQ(find.findString(@"hello"), 4u);

    pages.expectMatchesReferenceAfterFind({ background("main frame"_s, mainDimPoint) });
    if (GetParam() == SiteIsolation::On) {
        EXPECT_TRUE(Util::waitFor([&] {
            return [[webView _findMatchRectsByFrameForTesting] count] == 2;
        }));
    } else {
        [webView waitForNextPresentationUpdate];
        EXPECT_EQ([[webView _findMatchRectsByFrameForTesting] count], 0u);
    }
    EXPECT_EQ(findOverlayLayerStates(webView).size(), GetParam() == SiteIsolation::On ? 1u : 0u);
}

} // namespace TestWebKitAPI

#endif // PLATFORM(IOS_FAMILY)
