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
#import "Helpers/cocoa/FindInteractionTester.h"
#import "Helpers/cocoa/FindStateSnapshot.h"
#import "Helpers/cocoa/FindTestFixtures.h"
#import "Helpers/cocoa/PDFTestHelpers.h"
#import "Helpers/cocoa/PrivateFindSPITester.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import "UIKitSPIForTesting.h"
#import <WebCore/Color.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKNavigationResponse.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <signal.h>
#import <wtf/BlockPtr.h>

@interface WKWebView () <UITextSearching>
- (void)didBeginTextSearchOperation;
@end

namespace TestWebKitAPI {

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

    static RetainPtr<WKWebViewConfiguration> configurationWithInternals()
    {
        return [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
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

} // namespace TestWebKitAPI

#endif // HAVE(UIFINDINTERACTION)
