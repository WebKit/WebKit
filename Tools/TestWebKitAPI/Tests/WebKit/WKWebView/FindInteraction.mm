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

#if HAVE(UIFINDINTERACTION)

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

@interface WKWebView () <UITextSearching>
- (void)didBeginTextSearchOperation;
@end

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

    static RetainPtr<UITextSearchOptions> searchOptions(UITextSearchMatchMethod method, NSStringCompareOptions compareOptions = NSCaseInsensitiveSearch)
    {
        RetainPtr options = adoptNS([UITextSearchOptions new]);
        [options setWordMatchMethod:method];
        [options setStringCompareOptions:compareOptions];
        return options;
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
        "hello hello hello hello hello hello hello hello hello hello hello hello</p>"_s), GetParam() };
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
    static constexpr auto highlightColor { WebCore::SRGBA<uint8_t> { 255, 228, 56 } };

    find.didBeginTextSearchOperation();
    auto ranges { find.performTextSearch(@"hello") };
    EXPECT_EQ([ranges count], 36u);
    for (UITextRange *range in ranges.get())
        find.decorateFoundTextRange(range, UITextSearchFoundTextStyleFound);
    find.decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);

    auto isHighlightColor { [](std::optional<WebCore::SRGBA<uint8_t>> color) {
        return color && color->resolved().red >= 253 && std::abs(color->resolved().green - highlightColor.resolved().green) <= 3 && std::abs(color->resolved().blue - highlightColor.resolved().blue) <= 3;
    } };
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

    kill(childProcessIdentifier, SIGKILL);
    while (!kill(childProcessIdentifier, 0))
        Util::spinRunLoop();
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

struct FindOverlayPageOptions {
    CGFloat deviceScale { 0 };
    bool acceleratedDrawing { true };
    bool siteIsolationSharedProcess { true };
    bool findOverlayInUIProcess { true };
    bool editable { false };
    bool withInternals { false };
    bool unifiedPDF { false };
    bool mobileContentMode { false };
};

class FindInteractionOverlay : public FindInteraction {
protected:
    using PageOptions = FindOverlayPageOptions;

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

        void captureBeforeFind()
        {
            m_testedBefore = compositeLayerTree(testedWebView());
            m_referenceBefore = compositeLayerTree(referenceWebView());
        }

        void expectMatchesReference(const Vector<Sample>& samples, TestWKWebView *tested = nil) const
        {
            if (!tested)
                tested = testedWebView();
            ASSERT_TRUE(waitForFindOverlayToFadeIn(referenceWebView())) << "the reference shows no find overlay";
            expectHoleSamplesCoverDrawnText(referenceWebView(), samples);
            ASSERT_TRUE(expectShowsHolesAndBackground(referenceWebView(), samples, "the reference"_s));
            auto reference { compositeLayerTree(referenceWebView()) };

            EXPECT_TRUE(waitForFindOverlayToFadeIn(tested));
            waitUntil(MonotonicTime::now() + matchTimeout, [&] {
                auto composite { compositeLayerTree(tested) };
                return std::ranges::all_of(samples, [&](auto& sample) {
                    return largestChannelDifference(composite.meanColorInRect(sample.rect), reference.meanColorInRect(sample.rect)) <= tolerance(sample);
                });
            });
            auto composite { compositeLayerTree(tested) };
            auto page { compositeLayerTree(tested, FindOverlayInComposite::Excluded) };
            for (auto& sample : samples) {
                auto color { composite.meanColorInRect(sample.rect) };
                auto referenceColor { reference.meanColorInRect(sample.rect) };
                EXPECT_LE(largestChannelDifference(color, referenceColor), tolerance(sample)) << sample.description << " at " << sample.rect << ": " << colorDescription(color) << ", the reference " << colorDescription(referenceColor) << ", the page under the find overlay " << colorDescription(page.meanColorInRect(sample.rect));
            }
        }

        void expectRegionMatchesReference(CGRect rect, int tolerance, const Vector<Sample>& samples) const
        {
            ASSERT_TRUE(m_testedBefore && m_referenceBefore) << "captureBeforeFind() was not called";
            ASSERT_TRUE(waitForFindOverlayToFadeIn(referenceWebView())) << "the reference shows no find overlay";
            expectHoleSamplesCoverDrawnText(referenceWebView(), samples);
            ASSERT_TRUE(expectShowsHolesAndBackground(referenceWebView(), samples, "the reference"_s));
            auto reference { compositeLayerTree(referenceWebView()) };

            EXPECT_TRUE(waitForFindOverlayToFadeIn(testedWebView()));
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

    private:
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
            if (isReference == IsReference::No) {
                if (!configuration)
                    configuration = adoptNS([WKWebViewConfiguration new]);
                setFindOverlayInUIProcessEnabled(configuration, options.findOverlayInUIProcess);
            }
#if ENABLE(UNIFIED_PDF)
            if (options.unifiedPDF) {
                configuration = configurationForWebViewTestingUnifiedPDF();
                if (isReference == IsReference::No)
                    setFindOverlayInUIProcessEnabled(configuration, options.findOverlayInUIProcess);
            }
#endif
            configuration = configurationForLayerTreeComposite(WTF::move(configuration));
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
            m_referenceFind.emplace(referenceWebView());
            m_testedFind.emplace(testedWebView());
        }

        FindTestPage m_reference;
        FindTestPage m_tested;
        const bool m_usesAcceleratedDrawing;
        std::optional<FindInteractionTester> m_referenceFind;
        std::optional<FindInteractionTester> m_testedFind;
        std::optional<LayerTreeComposite> m_testedBefore;
        std::optional<LayerTreeComposite> m_referenceBefore;
    };

    void checkSubpixelChildFrameHolesAreOnTheChildFrameText(CGFloat deviceScale, bool isNested);
    void checkHolesFollowUIProcessScroll(const FrameSpec&, NOESCAPE const Function<void(TestWKWebView *)>& scroll, CGSize expectedOffset);
    void checkDocumentOverlay(bool installedBeforeFind);
    static HTTPServer::ResponseMap pageWithCrossSiteChildFrameResources(Vector<std::pair<String, String>>&& otherPathsAndMarkup = { });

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

    private:
        FindTestPage m_page;
        FindInteractionTester m_find;
    };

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

};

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
        PagePair pages { root, GetParam(), { .findOverlayInUIProcess = GetParam() == SiteIsolation::On } };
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

void FindInteractionOverlay::checkDocumentOverlay(bool installedBeforeFind)
{
    // The mock document overlay strokes a green rect 20 points wide whose left edge is centered 50 points in.
    static constexpr CGRect strokeRect { { 47, 397 }, { 6, 6 } };
    PagePair pages { FindTestFixtures::mainAndChildFrame("hello"_s, "hello"_s), GetParam(), { .withInternals = true } };
    auto installDocumentOverlay { [&pages] {
        pages.forEachWebView([](TestWKWebView *webView, FindInteractionTester&) {
            EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"!!window.internals.installMockPageOverlay('document')"] boolValue]);
            [webView waitForNextPresentationUpdate];
        });
    } };
    if (installedBeforeFind)
        installDocumentOverlay();
    pages.beginFindSessionAndDecorateEveryMatch(@"hello", 4);
    if (!installedBeforeFind)
        installDocumentOverlay();

    LayerTreeComposite::MeanColor stroke { };
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        stroke = compositeLayerTree(pages.referenceWebView(), FindOverlayInComposite::Excluded).meanColorInRect(strokeRect);
        return stroke.green - stroke.red > 150;
    })) << "the sample is not on the document overlay's stroke: " << colorDescription(stroke);
    pages.expectMatchesReference({
        { "document overlay stroke"_s, strokeRect, installedBeforeFind ? SampleKind::Background : SampleKind::Undimmed },
        pages.hole("first child frame match"_s, { 0 }, @"hello", 0),
        background("main frame"_s, mainDimPoint),
        background("child frame"_s, childDimPoint),
    });
}

TEST_P(FindInteractionOverlayWithSiteIsolation, DocumentOverlayInstalledAfterFindIsNotDimmed)
{
    checkDocumentOverlay(false);
}

TEST_P(FindInteractionOverlayWithSiteIsolation, DocumentOverlayInstalledBeforeFindIsDimmedAsWithoutSiteIsolation)
{
    checkDocumentOverlay(true);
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

TEST_P(FindInteractionOverlayWithSiteIsolation, HighlightedMatchHoleShowsPageHighlight)
{
    OverlayPage page { FindTestFixtures::mainAndChildFrame("nothing"_s, "hello"_s), GetParam() };
    RetainPtr webView { page.webView() };
    ASSERT_EQ(hasOwnProcess(webView, { 0 }), GetParam() == SiteIsolation::On);
    page.find().didBeginTextSearchOperation();
    auto ranges { decorateEveryMatch(page.find(), @"hello") };
    ASSERT_EQ([ranges count], 2u);
    page.find().decorateFoundTextRange([ranges firstObject], UITextSearchFoundTextStyleHighlighted);
    ASSERT_TRUE(waitForFindOverlayToFadeIn(webView));

    CGRect highlightedMatchRect { matchRect(webView, { 0 }, @"hello", 0) };
    CGRect sampleRect { CGRectInset(highlightedMatchRect, 1, 1) };
    EXPECT_TRUE(waitUntil(MonotonicTime::now() + matchTimeout, [&] {
        return largestChannelDifference(compositeLayerTree(webView).meanColorInRect(sampleRect), compositeLayerTree(webView, FindOverlayInComposite::Excluded).meanColorInRect(sampleRect)) <= 3;
    })) << "the highlighted match is " << colorDescription(compositeLayerTree(webView).meanColorInRect(sampleRect)) << " where the page under the find overlay is " << colorDescription(compositeLayerTree(webView, FindOverlayInComposite::Excluded).meanColorInRect(sampleRect));
    bool holeCoversHighlightedMatch { false };
    for (NSValue *value in [webView _findOverlayHoleRectsForTesting])
        holeCoversHighlightedMatch |= CGRectContainsRect(value.CGRectValue, sampleRect);
    EXPECT_TRUE(holeCoversHighlightedMatch);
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

} // namespace TestWebKitAPI

#endif // HAVE(UIFINDINTERACTION)
