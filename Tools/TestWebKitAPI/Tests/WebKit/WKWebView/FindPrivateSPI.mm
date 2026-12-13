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

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/FindStateSnapshot.h"
#import "Helpers/cocoa/FindTestFixtures.h"
#import "Helpers/cocoa/PDFTestHelpers.h"
#import "Helpers/cocoa/PrivateFindSPITester.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <CoreGraphics/CGGeometry.h>
#import <WebKit/WKContentWorld.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKFrameTreeNode.h>

namespace TestWebKitAPI {

class FindPrivateSPI : public ::testing::TestWithParam<SiteIsolation> {
protected:
    static constexpr auto stepOptions = static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsDetermineMatchIndex);
    static constexpr auto stepBackwardsOptions = static_cast<_WKFindOptions>(stepOptions | _WKFindOptionsBackwards);
};

INSTANTIATE_TEST_SUITE_P(FindInPage, FindPrivateSPI, testing::Values(SiteIsolation::Off, SiteIsolation::On), [](auto& info) {
    return std::string { info.param == SiteIsolation::On ? "SiteIsolation" : "NoSiteIsolation" };
});

TEST_P(FindPrivateSPI, CountStringMatches)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello hello hello</p>"_s), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 3u);
    EXPECT_EQ(find.countStringMatches(@"goodbye", _WKFindOptionsCaseInsensitive), 0u);
}

TEST_P(FindPrivateSPI, CountStringMatchesOverMaxCount)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello hello hello</p>"_s), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive, 2), static_cast<unsigned>(-1));
}

TEST_P(FindPrivateSPI, StepForwardAndBackward)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello hello hello</p>"_s), GetParam() };
    PrivateFindSPITester find { page.webView() };

    for (int expectedIndex : { 0, 1, 2, 0 }) {
        auto result = find.findString(@"hello", stepOptions);
        EXPECT_TRUE(result.found);
        EXPECT_EQ(result.matchCount, 3u);
        EXPECT_EQ(result.matchIndex, expectedIndex);
    }
    for (int expectedIndex : { 2, 1 }) {
        auto result = find.findString(@"hello", stepBackwardsOptions);
        EXPECT_EQ(result.matchIndex, expectedIndex);
    }
}

TEST_P(FindPrivateSPI, StepWithoutWrapFailsAtEnd)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello hello</p>"_s), GetParam() };
    PrivateFindSPITester find { page.webView() };

    auto noWrap = static_cast<_WKFindOptions>(stepOptions & ~_WKFindOptionsWrapAround);
    EXPECT_TRUE(find.findString(@"hello", noWrap).found);
    EXPECT_TRUE(find.findString(@"hello", noWrap).found);
    EXPECT_FALSE(find.findString(@"hello", noWrap).found);
    auto mainFrame = FindStateSnapshot::capture(page.webView()).frame({ });
    ASSERT_TRUE(mainFrame);
    EXPECT_WK_STREQ("", mainFrame->selectedText);
}

TEST_P(FindPrivateSPI, CaseSensitivity)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>Hello hello</p>"_s), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 2u);
    EXPECT_EQ(find.countStringMatches(@"hello", static_cast<_WKFindOptions>(0)), 1u);
}

TEST_P(FindPrivateSPI, AtWordStarts)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello othello</p>"_s), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 2u);
    EXPECT_EQ(find.countStringMatches(@"hello", static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsAtWordStarts)), 1u);
}

TEST_P(FindPrivateSPI, ChangingSearchStringResetsMatchIndex)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello hello help</p>"_s), GetParam() };
    PrivateFindSPITester find { page.webView() };

    find.findString(@"hello", stepOptions);
    EXPECT_EQ(find.findString(@"hello", stepOptions).matchIndex, 1);
    auto result = find.findString(@"hel", stepOptions);
    EXPECT_EQ(result.matchCount, 3u);
    EXPECT_EQ(result.matchIndex, 0);
}

TEST_P(FindPrivateSPI, NoMatch)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello</p>"_s), GetParam() };
    PrivateFindSPITester find { page.webView() };

    auto result = find.findString(@"goodbye", stepOptions);
    EXPECT_FALSE(result.found);
}

TEST_P(FindPrivateSPI, HideFindUI)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p>hello</p>"_s), GetParam() };
    PrivateFindSPITester find { page.webView() };

    find.findString(@"hello", static_cast<_WKFindOptions>(stepOptions | _WKFindOptionsShowFindIndicator));
    auto before = FindStateSnapshot::capture(page.webView());
    auto mainFrameBefore = before.frame({ });
    ASSERT_TRUE(mainFrameBefore);
    EXPECT_WK_STREQ("hello", mainFrameBefore->selectedText);
#if PLATFORM(MAC)
    // iOS paints the find indicator as a web process page overlay rather than a UI process WebTextIndicatorLayer.
    EXPECT_FALSE(CGRectIsNull(before.textIndicatorRect));
#endif

    find.hideFindUI();
    auto after = FindStateSnapshot::capture(page.webView());
    auto mainFrameAfter = after.frame({ });
    ASSERT_TRUE(mainFrameAfter);
    EXPECT_WK_STREQ("hello", mainFrameAfter->selectedText);
#if PLATFORM(MAC)
    EXPECT_TRUE(CGRectIsNull(after.textIndicatorRect));
#endif
}

TEST_P(FindPrivateSPI, CountAcrossCrossOriginFrames)
{
    FindTestPage page { FindTestFixtures::matchesInEveryFrame(), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 4u);
}

TEST_P(FindPrivateSPI, StepAcrossCrossOriginFrames)
{
    FindTestPage page { FindTestFixtures::matchesInEveryFrame(), GetParam() };
    PrivateFindSPITester find { page.webView() };

    Vector<Vector<unsigned>> expectedFrames { { }, { 0 }, { 1 }, { 2 }, { } };
    Vector<int> expectedIndices { 0, 1, 2, 3, 0 };
    for (size_t i = 0; i < expectedFrames.size(); ++i) {
        auto result = find.findString(@"hello", stepOptions);
        EXPECT_EQ(result.matchCount, 4u);
        EXPECT_EQ(result.matchIndex, expectedIndices[i]) << "step " << i;
        EXPECT_EQ(FindStateSnapshot::capture(page.webView()).framesWithSelection(), Vector<Vector<unsigned>> { expectedFrames[i] }) << "step " << i;
    }
}

TEST_P(FindPrivateSPI, SkipsFramesWithoutMatches)
{
    FindTestPage page { FindTestFixtures::emptyChildFrames(), GetParam() };
    PrivateFindSPITester find { page.webView() };

    find.findString(@"hello", stepOptions);
    find.findString(@"hello", stepOptions);
    auto secondChildFrame = FindStateSnapshot::capture(page.webView()).frame({ 1 });
    ASSERT_TRUE(secondChildFrame);
    EXPECT_WK_STREQ("hello", secondChildFrame->selectedText);
}

TEST_P(FindPrivateSPI, HiddenChildFrame)
{
    FindTestPage page { FindTestFixtures::hiddenChildFrame(), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 1u);
}

TEST_P(FindPrivateSPI, ChildFrameInZeroHeightClipper)
{
    FindTestPage page { FindTestFixtures::childFrameInZeroHeightClipper(), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 1u);
}

TEST_P(FindPrivateSPI, AbsolutelyPositionedChildFrameInZeroHeightClipper)
{
    FindTestPage page { FindTestFixtures::absolutelyPositionedChildFrameInZeroHeightClipper(), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 2u);
}

TEST_P(FindPrivateSPI, GrandchildOfChildFrameInZeroHeightClipper)
{
    FindTestPage page { FindTestFixtures::grandchildOfChildFrameInZeroHeightClipper(), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 1u);
}

TEST_P(FindPrivateSPI, ZeroSizeChildFrame)
{
    FindTestPage page { FindTestFixtures::zeroSizeChildFrame(), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 2u);
}

TEST_P(FindPrivateSPI, GrandchildOfHiddenChildFrame)
{
    FindTestPage page { FindTestFixtures::grandchildOfHiddenChildFrame(), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 1u);
}

TEST_P(FindPrivateSPI, NestedFrames)
{
    FindTestPage page { FindTestFixtures::nestedABA(), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"hello", _WKFindOptionsCaseInsensitive), 3u);
    find.findString(@"hello", stepOptions);
    find.findString(@"hello", stepOptions);
    auto result = find.findString(@"hello", stepOptions);
    EXPECT_EQ(result.matchIndex, 2);
    auto grandchildFrame = FindStateSnapshot::capture(page.webView()).frame({ 0, 0 });
    ASSERT_TRUE(grandchildFrame);
    EXPECT_WK_STREQ("hello", grandchildFrame->selectedText);
}

TEST_P(FindPrivateSPI, MatchAddedBetweenSteps)
{
    FindTestPage page { FindTestFixtures::singleFrame("<p id='p'>hello hello</p>"_s), GetParam() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.findString(@"hello", stepOptions).matchCount, 2u);
    [page.webView() objectByEvaluatingJavaScript:@"p.append(' hello')"];
    auto result = find.findString(@"hello", stepOptions);
    EXPECT_EQ(result.matchCount, 3u);
    EXPECT_EQ(result.matchIndex, 1);
}

// The back/forward cache has no capacity on watchOS.
#if !PLATFORM(WATCHOS)
static void expectNoFindHighlightsAfterBackForwardRestore(SiteIsolation siteIsolation, NSString *navigationURL)
{
    HTTPServer::ResponseMap resources;
    resources.add("/next"_s, HTTPResponse { "<p>next</p>"_s });
    FindTestPage page { FindTestFixtures::crossOriginChild(), siteIsolation, [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES], WTF::move(resources) };
    TestWKWebView *webView { page.webView() };
    ASSERT_TRUE([webView _isUsingBackForwardCache]);
    PrivateFindSPITester find { webView };
    [webView objectByEvaluatingJavaScript:@"window.loadedBeforeNavigation = true"];
    [webView objectByEvaluatingJavaScript:@"window.loadedBeforeNavigation = true" inFrame:[webView firstChildFrame]];

    find.findString(@"hello", static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowHighlight));
    EXPECT_EQ(textMatchMarkerCountInFrame(webView, [webView mainFrame].info), 1u);
    EXPECT_EQ(textMatchMarkerCountInFrame(webView, [webView firstChildFrame]), 1u);

    [webView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", navigationURL] completionHandler:nil];
    [webView _test_waitForDidFinishNavigationWhileIgnoringSSLErrors];
    [webView goBack];
    [webView _test_waitForDidFinishNavigationWhileIgnoringSSLErrors];
    ASSERT_TRUE(Util::waitFor([&] {
        return [webView mainFrame].childFrames.count == 1;
    }));
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.loadedBeforeNavigation === true"] boolValue]);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.loadedBeforeNavigation === true" inFrame:[webView firstChildFrame]] boolValue]);

    EXPECT_EQ(textMatchMarkerCountInFrame(webView, [webView mainFrame].info), 0u);
    EXPECT_EQ(textMatchMarkerCountInFrame(webView, [webView firstChildFrame]), 0u);
}

TEST_P(FindPrivateSPI, BackForwardRestoreAfterSameSiteNavigationHasNoFindHighlights)
{
    expectNoFindHighlightsAfterBackForwardRestore(GetParam(), @"/next");
}

TEST(SiteIsolation, BackForwardRestoreAfterCrossSiteNavigationHasNoFindHighlights)
{
    expectNoFindHighlightsAfterBackForwardRestore(SiteIsolation::On, @"https://c.com/next");
}
#endif // !PLATFORM(WATCHOS)

#if PLATFORM(IOS_FAMILY)

static constexpr auto findIndicatorPageHead { "<meta name='viewport' content='width=device-width, initial-scale=1'><style>body { margin: 0; font: 24px/32px Helvetica; background: white; color: black; -webkit-text-size-adjust: none } p { margin: 0; padding: 8px 16px }</style>"_s };

static String findIndicatorPage(ASCIILiteral body)
{
    return makeString(findIndicatorPageHead, body);
}

// The cover dims the ActiveTextMatch marker at the match but not the find indicator above the cover.
static String findIndicatorPageUnderTranslucentCover(ASCIILiteral body)
{
    return makeString(findIndicatorPageHead, body, "<div style='position: fixed; inset: 0; background: rgba(0, 0, 255, 0.5)'></div>"_s);
}

static Vector<CGRect> insetMatchRects(const Vector<CGRect>& matchRects)
{
    return matchRects.map([](auto& rect) {
        return CGRectInset(rect, 2, 2);
    });
}

static bool isColorNear(const LayerTreeComposite::MeanColor& color, const LayerTreeComposite::MeanColor& expectedColor, double tolerance)
{
    return std::abs(color.red - expectedColor.red) <= tolerance && std::abs(color.green - expectedColor.green) <= tolerance && std::abs(color.blue - expectedColor.blue) <= tolerance;
}

enum class FrameSite : bool { SameSite, CrossSite };
enum class FindIndicatorAtMatch : bool { Absent, Present };

class FindIndicatorComparison {
public:
    FindIndicatorComparison(const FrameSpec& root, SiteIsolation siteIsolation)
        : m_siteIsolation { siteIsolation }
        , m_testedPage { root, siteIsolation, configurationForLayerTreeComposite() }
        , m_referencePage { root, SiteIsolation::Off, configurationForLayerTreeComposite() }
        , m_testedFind { m_testedPage.webView() }
        , m_referenceFind { m_referencePage.webView() }
    {
    }

    TestWKWebView *testedWebView() const { return m_testedPage.webView(); }
    TestWKWebView *referenceWebView() const { return m_referencePage.webView(); }

    void expectFrameProcess(const Vector<unsigned>& path, FrameSite site) const
    {
        EXPECT_EQ(processIdentifier(referenceWebView(), path), processIdentifier(referenceWebView(), { }));
        bool frameHasOwnProcess { processIdentifier(testedWebView(), path) != processIdentifier(testedWebView(), { }) };
        EXPECT_EQ(frameHasOwnProcess, site == FrameSite::CrossSite && m_siteIsolation == SiteIsolation::On);
    }

    void findString(NSString *text, _WKFindOptions options)
    {
        auto optionsWithFindIndicator { static_cast<_WKFindOptions>(options | _WKFindOptionsShowFindIndicator) };
        EXPECT_TRUE(m_referenceFind.findString(text, optionsWithFindIndicator).found);
        EXPECT_TRUE(m_testedFind.findString(text, optionsWithFindIndicator).found);

        auto testedState { FindStateSnapshot::capture(testedWebView()) };
        auto referenceState { FindStateSnapshot::capture(referenceWebView()) };
        EXPECT_EQ(testedState.framesWithSelection(), referenceState.framesWithSelection());
        EXPECT_DOUBLE_EQ(testedState.contentOffset.x, referenceState.contentOffset.x);
        EXPECT_DOUBLE_EQ(testedState.contentOffset.y, referenceState.contentOffset.y);
        ASSERT_EQ(testedState.frames.size(), referenceState.frames.size());
        for (size_t index = 0; index < testedState.frames.size(); ++index) {
            EXPECT_DOUBLE_EQ(testedState.frames[index].scrollPosition.x, referenceState.frames[index].scrollPosition.x) << "frame " << index;
            EXPECT_DOUBLE_EQ(testedState.frames[index].scrollPosition.y, referenceState.frames[index].scrollPosition.y) << "frame " << index;
        }
    }

    void hideFindUI()
    {
        m_referenceFind.hideFindUI();
        m_testedFind.hideFindUI();
    }

    void expectFindIndicatorAsInReference(const Vector<unsigned>& framePath, NSString *text, Vector<CGRect> (*regionsForMatchRects)(const Vector<CGRect>&) = insetMatchRects)
    {
        expectMatchAsInReference(framePath, text, 0, FindIndicatorAtMatch::Present, regionsForMatchRects);
    }

    void expectMatchAsInReference(const Vector<unsigned>& framePath, NSString *text, unsigned occurrence, FindIndicatorAtMatch findIndicatorAtMatch, Vector<CGRect> (*regionsForMatchRects)(const Vector<CGRect>&) = insetMatchRects)
    {
        auto testedMatchRects { matchRectsInWebView(testedWebView(), framePath, text, occurrence) };
        auto referenceMatchRects { matchRectsInWebView(referenceWebView(), framePath, text, occurrence) };
        ASSERT_FALSE(referenceMatchRects.isEmpty());
        ASSERT_EQ(testedMatchRects.size(), referenceMatchRects.size());
        for (size_t index = 0; index < testedMatchRects.size(); ++index) {
            EXPECT_NEAR(CGRectGetMinX(testedMatchRects[index]), CGRectGetMinX(referenceMatchRects[index]), 1) << "match rect " << index;
            EXPECT_NEAR(CGRectGetMinY(testedMatchRects[index]), CGRectGetMinY(referenceMatchRects[index]), 1) << "match rect " << index;
            EXPECT_NEAR(CGRectGetWidth(testedMatchRects[index]), CGRectGetWidth(referenceMatchRects[index]), 1) << "match rect " << index;
            EXPECT_NEAR(CGRectGetHeight(testedMatchRects[index]), CGRectGetHeight(referenceMatchRects[index]), 1) << "match rect " << index;
        }

        auto testedRegions { regionsForMatchRects(testedMatchRects) };
        auto referenceRegions { regionsForMatchRects(referenceMatchRects) };
        ASSERT_FALSE(referenceRegions.isEmpty());
        ASSERT_EQ(testedRegions.size(), referenceRegions.size());

        // The find indicator is yellow and the cover is blue, so red exceeds blue at the match only while the find indicator draws.
        static constexpr double minimumRedAndBlueDifference { 30 };
        Vector<LayerTreeComposite::MeanColor> referenceColors;
        bool didReferenceReachExpectedState { Util::waitFor([this, &referenceColors, &referenceRegions, findIndicatorAtMatch] {
            auto composite { compositeLayerTree(referenceWebView()) };
            referenceColors = referenceRegions.map([&composite](auto& region) {
                return composite.meanColorInRect(region);
            });
            auto& matchColor { referenceColors.first() };
            if (findIndicatorAtMatch == FindIndicatorAtMatch::Present)
                return matchColor.red - matchColor.blue > minimumRedAndBlueDifference;
            return matchColor.blue - matchColor.red > minimumRedAndBlueDifference;
        }) };
        ASSERT_TRUE(didReferenceReachExpectedState);

        static constexpr double colorTolerance { 3 };
        Vector<LayerTreeComposite::MeanColor> testedColors;
        Util::waitFor([this, &testedColors, &testedRegions, &referenceColors] {
            auto composite { compositeLayerTree(testedWebView()) };
            testedColors = testedRegions.map([&composite](auto& region) {
                return composite.meanColorInRect(region);
            });
            for (size_t index = 0; index < testedColors.size(); ++index) {
                if (!isColorNear(testedColors[index], referenceColors[index], colorTolerance))
                    return false;
            }
            return true;
        });
        for (size_t index = 0; index < testedColors.size(); ++index) {
            EXPECT_NEAR(testedColors[index].red, referenceColors[index].red, colorTolerance) << "region " << index;
            EXPECT_NEAR(testedColors[index].green, referenceColors[index].green, colorTolerance) << "region " << index;
            EXPECT_NEAR(testedColors[index].blue, referenceColors[index].blue, colorTolerance) << "region " << index;
        }
    }

private:
    static pid_t processIdentifier(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        RetainPtr<_WKFrameTreeNode> node { [webView mainFrame] };
        for (auto index : path)
            node = [node childFrames][index];
        return [[node info] _processIdentifier];
    }

    SiteIsolation m_siteIsolation;
    FindTestPage m_testedPage;
    FindTestPage m_referencePage;
    PrivateFindSPITester m_testedFind;
    PrivateFindSPITester m_referenceFind;
};

// The reference runs without site isolation, so a comparison without site isolation would compare two identical web views.
class FindPrivateSPIWithSiteIsolation : public FindPrivateSPI { };

INSTANTIATE_TEST_SUITE_P(FindInPage, FindPrivateSPIWithSiteIsolation, testing::Values(SiteIsolation::On), [](auto&) {
    return std::string { "SiteIsolation" };
});

TEST_P(FindPrivateSPIWithSiteIsolation, FindIndicatorShowsForMatchInScrolledCrossSiteFrame)
{
    FindIndicatorComparison comparison { {
        .body = findIndicatorPage("<p>nothing here</p>"_s),
        .children = { {
            .host = "b.com"_s,
            // The spacer keeps the scroll of the find under half the frame's height. With site isolation, a layer in a cross-site
            // frame scrolled further gets no backing store, a compositing coverage bug outside the find indicator.
            .body = findIndicatorPageUnderTranslucentCover("<div style='height: 276px'></div><p>hello</p><div style='height: 1000px'></div>"_s),
            .iframeAttributes = "style='width: 300px; height: 400px'"_s,
        } },
    }, GetParam() };
    comparison.expectFrameProcess({ 0 }, FrameSite::CrossSite);

    comparison.findString(@"hello", stepOptions);
    auto childFrame { FindStateSnapshot::capture(comparison.referenceWebView()).frame({ 0 }) };
    ASSERT_TRUE(childFrame);
    EXPECT_GT(childFrame->scrollPosition.y, 50);
    comparison.expectFindIndicatorAsInReference({ 0 }, @"hello");
}

static Vector<CGRect> secondLineAndNotchRegions(const Vector<CGRect>& matchRects)
{
    EXPECT_EQ(matchRects.size(), 2u);
    if (matchRects.size() != 2)
        return { };
    CGRect firstLine { matchRects[0] };
    CGRect secondLine { matchRects[1] };
    CGRect rightOfFirstLine { CGRectMake(CGRectGetMaxX(firstLine), CGRectGetMinY(firstLine), CGRectGetMaxX(secondLine) - CGRectGetMaxX(firstLine), CGRectGetHeight(firstLine)) };
    // Leaves out the find indicator's margin and rounded corners.
    static constexpr CGFloat notchInset { 8 };
    return { CGRectInset(secondLine, 2, 2), CGRectInset(rightOfFirstLine, notchInset, notchInset) };
}

TEST_P(FindPrivateSPIWithSiteIsolation, FindIndicatorShowsForMatchInScaledCrossSiteFrame)
{
    FindIndicatorComparison comparison { {
        .body = findIndicatorPage("<p>nothing here</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = findIndicatorPageUnderTranslucentCover("<p style='width: 9ch; font: 20px/30px monospace'>hello wonderful</p>"_s),
            .iframeAttributes = "style='border: 0; transform: scale(1.5); transform-origin: 0 0'"_s,
        } },
    }, GetParam() };
    comparison.expectFrameProcess({ 0 }, FrameSite::CrossSite);

    comparison.findString(@"hello wonderful", stepOptions);
    comparison.expectFindIndicatorAsInReference({ 0 }, @"hello wonderful", secondLineAndNotchRegions);
}

TEST_P(FindPrivateSPIWithSiteIsolation, FindIndicatorShowsForMatchInSameSiteFrameNestedInCrossSiteFrame)
{
    FindIndicatorComparison comparison { {
        .body = findIndicatorPage("<p>nothing here</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = findIndicatorPage("<p>nothing here</p>"_s),
            .iframeAttributes = "style='width: 400px; height: 300px'"_s,
            .children = { { .body = findIndicatorPageUnderTranslucentCover("<p>hello</p>"_s) } },
        } },
    }, GetParam() };
    comparison.expectFrameProcess({ 0 }, FrameSite::CrossSite);
    comparison.expectFrameProcess({ 0, 0 }, FrameSite::SameSite);

    comparison.findString(@"hello", stepOptions);
    comparison.expectFindIndicatorAsInReference({ 0, 0 }, @"hello");
}

TEST_P(FindPrivateSPIWithSiteIsolation, FindIndicatorShowsForMatchInChildOfCrossSiteFrame)
{
    FindIndicatorComparison comparison { {
        .body = findIndicatorPage("<p>nothing here</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = findIndicatorPage("<p>nothing here</p>"_s),
            .iframeAttributes = "style='width: 400px; height: 300px'"_s,
            .children = { { .host = "b.com"_s, .body = findIndicatorPageUnderTranslucentCover("<p>hello</p>"_s) } },
        } },
    }, GetParam() };
    comparison.expectFrameProcess({ 0 }, FrameSite::CrossSite);
    comparison.expectFrameProcess({ 0, 0 }, FrameSite::CrossSite);

    comparison.findString(@"hello", stepOptions);
    comparison.expectFindIndicatorAsInReference({ 0, 0 }, @"hello");
}

TEST_P(FindPrivateSPIWithSiteIsolation, FindIndicatorMovesToMatchInAnotherProcess)
{
    FindIndicatorComparison comparison { {
        .body = findIndicatorPageUnderTranslucentCover("<p>hello</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = findIndicatorPageUnderTranslucentCover("<p>hello</p><p>hello</p>"_s),
            .iframeAttributes = "style='position: relative; z-index: 1'"_s,
        } },
    }, GetParam() };
    comparison.expectFrameProcess({ 0 }, FrameSite::CrossSite);

    struct Match {
        Vector<unsigned> framePath;
        unsigned occurrence;
    };
    Vector<Match> matchesInFindOrder { { { }, 0 }, { { 0 }, 0 }, { { 0 }, 1 } };
    for (size_t step = 0; step <= matchesInFindOrder.size(); ++step) {
        comparison.findString(@"hello", stepOptions);
        size_t currentMatchIndex { step % matchesInFindOrder.size() };
        for (size_t index = 0; index < matchesInFindOrder.size(); ++index) {
            SCOPED_TRACE(testing::Message() << "step " << step << ", match " << index);
            auto findIndicatorAtMatch { index == currentMatchIndex ? FindIndicatorAtMatch::Present : FindIndicatorAtMatch::Absent };
            comparison.expectMatchAsInReference(matchesInFindOrder[index].framePath, @"hello", matchesInFindOrder[index].occurrence, findIndicatorAtMatch);
            if (HasFailure())
                return;
        }
    }
}

TEST_P(FindPrivateSPIWithSiteIsolation, HideFindUIHidesFindIndicatorInCrossSiteFrame)
{
    FindIndicatorComparison comparison { {
        .body = findIndicatorPage("<p>nothing here</p>"_s),
        .children = { { .host = "b.com"_s, .body = findIndicatorPageUnderTranslucentCover("<p>hello</p>"_s) } },
    }, GetParam() };
    comparison.expectFrameProcess({ 0 }, FrameSite::CrossSite);

    comparison.findString(@"hello", stepOptions);
    comparison.expectFindIndicatorAsInReference({ 0 }, @"hello");

    comparison.hideFindUI();
    comparison.expectMatchAsInReference({ 0 }, @"hello", 0, FindIndicatorAtMatch::Absent);
}

TEST_P(FindPrivateSPI, RemovingFrameWithMatchWhileFindIndicatorShowsDoesNotCrash)
{
    FindTestPage page { {
        .body = findIndicatorPage("<p>nothing here</p>"_s),
        .children = { {
            .host = "b.com"_s,
            .body = findIndicatorPage("<p>nothing here</p><div style='position: absolute; top: 0; width: 1px; height: 2000px'></div>"_s),
            .iframeAttributes = "style='width: 400px; height: 300px'"_s,
            .children = { { .host = "b.com"_s, .body = findIndicatorPage("<p>hello</p>"_s) } },
        } },
    }, GetParam() };
    RetainPtr webView { page.webView() };
    PrivateFindSPITester find { webView };
    EXPECT_TRUE(find.findString(@"hello", static_cast<_WKFindOptions>(stepOptions | _WKFindOptionsShowFindIndicator)).found);
    ASSERT_EQ(FindStateSnapshot::capture(webView).framesWithSelection(), (Vector<Vector<unsigned>> { { 0, 0 } }));

    RetainPtr childFrame { [webView firstChildFrame] };
    pid_t childFrameProcessIdentifier { [childFrame _processIdentifier] };
    [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').remove()" inFrame:childFrame];
    // A longer scroll would move the find indicator out of the coverage rect of the scrolled cross-site iframe.
    [webView objectByEvaluatingJavaScript:@"scrollTo(0, 10)" inFrame:childFrame];
    RetainPtr<id> renderingUpdateResult { [webView objectByCallingAsyncFunction:@"await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve))); return scrollY;" withArguments:nil inFrame:childFrame inContentWorld:WKContentWorld.pageWorld] };
    EXPECT_EQ([renderingUpdateResult intValue], 10);
    EXPECT_EQ([[webView firstChildFrame] _processIdentifier], childFrameProcessIdentifier);
}

#endif // PLATFORM(IOS_FAMILY)

#if ENABLE(UNIFIED_PDF)

TEST_P(FindPrivateSPI, CountInPDF)
{
    FindTestPage page { "/test.pdf"_s, GetParam(), configurationForWebViewTestingUnifiedPDF(), FindTestFixtures::pdfResources() };
    PrivateFindSPITester find { page.webView() };

    EXPECT_EQ(find.countStringMatches(@"555", _WKFindOptionsCaseInsensitive), 2u);
}

TEST_P(FindPrivateSPI, CountInCrossOriginPDF)
{
    FindTestPage page { FindTestFixtures::crossOriginChildPDF(), GetParam(), configurationForWebViewTestingUnifiedPDF(), FindTestFixtures::pdfResources() };
    PrivateFindSPITester find { page.webView() };

    NSArray<_WKFrameTreeNode *> *childFrames = [page.webView() mainFrame].childFrames;
    ASSERT_EQ(childFrames.count, 1u);
    EXPECT_WK_STREQ("application/pdf", [page.webView() objectByEvaluatingJavaScript:@"document.contentType" inFrame:childFrames.firstObject.info]);

    // FIXME(326398): FindController only searches a PDF plugin in the main frame.
    // Elsewhere, a subframe PDF in a subframe is shown as an image rather than in the PDF plugin, so it has no text to find.
    EXPECT_EQ(find.countStringMatches(@"555", _WKFindOptionsCaseInsensitive), 0u);
}

#endif // ENABLE(UNIFIED_PDF)

} // namespace TestWebKitAPI
