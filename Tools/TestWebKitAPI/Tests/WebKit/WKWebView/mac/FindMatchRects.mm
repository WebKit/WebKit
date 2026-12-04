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
#import "Helpers/cocoa/FindCAPITester.h"
#import "Helpers/cocoa/FindTestFixtures.h"
#import "Helpers/cocoa/PrivateFindSPITester.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKNavigationResponse.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFrameHandle.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <signal.h>
#import <wtf/BlockPtr.h>
#import <wtf/text/MakeString.h>

namespace TestWebKitAPI {

class FindMatchRects : public ::testing::TestWithParam<SiteIsolation> {
};

INSTANTIATE_TEST_SUITE_P(FindInPage, FindMatchRects, testing::Values(SiteIsolation::Off, SiteIsolation::On), [](auto& info) {
    return std::string { info.param == SiteIsolation::On ? "SiteIsolation" : "NoSiteIsolation" };
});

static constexpr auto overlayFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowOverlay) };

static RetainPtr<WKWebViewConfiguration> configurationWithFindOverlayInUIProcess(bool enabled = true)
{
    RetainPtr configuration { adoptNS([WKWebViewConfiguration new]) };
    setFeatureEnabled(configuration.get(), @"FindOverlayInUIProcessEnabled", enabled);
    return configuration;
}

static uint64_t frameIdentifier(WKFrameInfo *frame)
{
    return [frame _handle].frameID;
}

static bool hasOwnProcess(TestWKWebView *webView, WKFrameInfo *frame)
{
    return [frame _processIdentifier] != [webView mainFrame].info._processIdentifier;
}

struct ChildFrameLayout {
    RetainPtr<WKFrameInfo> childFrame;
    uint64_t mainFrameID { 0 };
    uint64_t childFrameID { 0 };
    bool childHasOwnProcess { false };
};

static ChildFrameLayout firstChildFrameLayout(TestWKWebView *webView)
{
    RetainPtr childFrame { [webView mainFrame].childFrames.firstObject.info };
    return { childFrame, frameIdentifier([webView mainFrame].info), frameIdentifier(childFrame.get()), hasOwnProcess(webView, childFrame.get()) };
}

static NSDictionary<NSString *, id> *findMatchRectsEntry(TestWKWebView *webView, uint64_t frameID)
{
    return [webView _findMatchRectsByFrameForTesting][@(frameID)];
}

static Vector<CGRect> findMatchRectsInPayloadOrder(TestWKWebView *webView, uint64_t frameID)
{
    Vector<CGRect> rects;
    for (NSValue *rect in findMatchRectsEntry(webView, frameID)[@"rects"])
        rects.append(rect.rectValue);
    return rects;
}

static Vector<CGRect> findMatchRects(TestWKWebView *webView, uint64_t frameID)
{
    auto rects { findMatchRectsInPayloadOrder(webView, frameID) };
    std::ranges::sort(rects, [](const CGRect& a, const CGRect& b) {
        return std::pair { CGRectGetMinY(a), CGRectGetMinX(a) } < std::pair { CGRectGetMinY(b), CGRectGetMinX(b) };
    });
    return rects;
}

static CGRect firstFindMatchRect(TestWKWebView *webView, uint64_t frameID)
{
    auto rects { findMatchRects(webView, frameID) };
    return rects.isEmpty() ? CGRectNull : rects.first();
}

static uint64_t findMatchRectsGeneration(TestWKWebView *webView, uint64_t frameID)
{
    return [findMatchRectsEntry(webView, frameID)[@"generation"] unsignedLongLongValue];
}

static unsigned receivedFindOverlayDataCount(TestWKWebView *webView, uint64_t frameID)
{
    return [[webView _receivedFindOverlayDataCountsByFrameForTesting][@(frameID)] unsignedIntValue];
}

static unsigned long long findMatchRectsLayerID(TestWKWebView *webView, uint64_t frameID)
{
    return [findMatchRectsEntry(webView, frameID)[@"layerID"] unsignedLongLongValue];
}

static bool waitForFindMatchRectCount(TestWKWebView *webView, uint64_t frameID, size_t count)
{
    return Util::waitFor([&] {
        return findMatchRects(webView, frameID).size() == count;
    });
}

static bool rectsAreNearlyEqual(CGRect a, CGRect b)
{
    auto nearlyEqual { [](CGFloat x, CGFloat y) {
        return std::abs(x - y) <= 1;
    } };
    return nearlyEqual(CGRectGetMinX(a), CGRectGetMinX(b)) && nearlyEqual(CGRectGetMinY(a), CGRectGetMinY(b)) && nearlyEqual(CGRectGetWidth(a), CGRectGetWidth(b)) && nearlyEqual(CGRectGetHeight(a), CGRectGetHeight(b));
}

// For a page with one match in the main frame and one in its first child.
static void expectRectsInEachRoot(TestWKWebView *webView)
{
    auto [childFrame, mainFrameID, childFrameID, childHasOwnProcess] { firstChildFrameLayout(webView) };
    if (childHasOwnProcess) {
        EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 1));
        EXPECT_TRUE(waitForFindMatchRectCount(webView, childFrameID, 1));
    } else
        EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 2));
}

TEST_P(FindMatchRects, AreRootContentsLayerRelative)
{
    FrameSpec root {
        .body = "<body style='margin: 0'><p style='position: absolute; left: 20px; top: 40px; margin: 0'>hello</p><div id='tail' style='position: absolute; top: 3000px'>tail</div>"_s,
        .children = { {
            .host = "b.com"_s,
            .body = "<body style='margin: 0'><p style='position: absolute; left: 10px; top: 30px; margin: 0'>hello</p><div id='tail' style='position: absolute; top: 2000px'>tail</div>"_s,
            .iframeAttributes = "style='position: absolute; left: 100px; top: 200px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
    FindTestPage page { root, GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };
    auto [childFrame, mainFrameID, childFrameID, childHasOwnProcess] { firstChildFrameLayout(webView) };

    find.findString(@"hello", overlayFindOptions);
    EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, childHasOwnProcess ? 1 : 2));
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
    NSDictionary *mainLayerBounds { [webView _propertiesOfLayerWithID:mainLayerID][@"bounds"] };
    EXPECT_NOT_NULL(mainLayerBounds);
    EXPECT_TRUE(CGRectContainsRect(CGRectMake([mainLayerBounds[@"x"] doubleValue], [mainLayerBounds[@"y"] doubleValue], [mainLayerBounds[@"width"] doubleValue], [mainLayerBounds[@"height"] doubleValue]), mainRect));
    unsigned long long childLayerID { childHasOwnProcess ? findMatchRectsLayerID(webView, childFrameID) : 0 };
    if (childHasOwnProcess)
        EXPECT_NE(childLayerID, 0u);
    auto rectsBeforeScroll { findMatchRects(webView, mainFrameID) };

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollTo(0, 100); document.getElementById('tail').style.top = '3001px'; document.body.offsetHeight; scrollY"] intValue], 100);
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(std::ranges::equal(findMatchRects(webView, mainFrameID), rectsBeforeScroll, rectsAreNearlyEqual));
    if (childHasOwnProcess)
        EXPECT_TRUE(rectsAreNearlyEqual(firstFindMatchRect(webView, childFrameID), childRect));

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollTo(0, 300); document.getElementById('tail').style.top = '2001px'; document.body.offsetHeight; scrollY" inFrame:childFrame.get()] intValue], 300);
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(rectsAreNearlyEqual(firstFindMatchRect(webView, mainFrameID), mainRect));
    EXPECT_EQ(findMatchRectsLayerID(webView, mainFrameID), mainLayerID);
    if (childHasOwnProcess) {
        EXPECT_TRUE(rectsAreNearlyEqual(firstFindMatchRect(webView, childFrameID), childRect));
        EXPECT_EQ(findMatchRectsLayerID(webView, childFrameID), childLayerID);
    } else
        EXPECT_EQ(findMatchRects(webView, mainFrameID).size(), 1u);
}

TEST_P(FindMatchRects, NestedLocalFrameConvertsToRootSpace)
{
    FrameSpec root {
        .body = "<p>hello</p>"_s,
        .children = { {
            .host = "b.com"_s,
            .body = "<body style='margin: 0'><p style='position: absolute; left: 10px; top: 30px; margin: 0'>hello</p>"_s,
            .iframeAttributes = "style='width: 400px; height: 300px; border: none'"_s,
            .children = { {
                .host = "b.com"_s,
                .body = "<body style='margin: 0'><p style='position: absolute; left: 5px; top: 10px; margin: 0'>hello</p>"_s,
                .iframeAttributes = "style='position: absolute; left: 50px; top: 100px; width: 200px; height: 150px; border: none'"_s,
            } },
        } },
    };
    FindTestPage page { root, GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    RetainPtr childFrame { [webView mainFrame].childFrames.firstObject };
    bool childHasOwnProcess { hasOwnProcess(webView, [childFrame info]) };
    uint64_t rootFrameID { frameIdentifier(childHasOwnProcess ? [childFrame info] : [webView mainFrame].info) };
    uint64_t nestedFrameID { frameIdentifier([childFrame childFrames].firstObject.info) };

    find.findString(@"hello", overlayFindOptions);
    EXPECT_TRUE(waitForFindMatchRectCount(webView, rootFrameID, childHasOwnProcess ? 2 : 3));
    EXPECT_NULL(findMatchRectsEntry(webView, nestedFrameID));

    auto rects { findMatchRects(webView, rootFrameID) };
    ASSERT_GE(rects.size(), 2u);
    CGRect childRect { rects[rects.size() - 2] };
    CGRect nestedRect { rects.last() };
    EXPECT_NEAR(CGRectGetMinX(nestedRect) - CGRectGetMinX(childRect), 45, 1);
    EXPECT_NEAR(CGRectGetMinY(nestedRect) - CGRectGetMinY(childRect), 80, 1);
}

TEST_P(FindMatchRects, ClearedOnHideFindUI)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };
    EXPECT_EQ(hasOwnProcess(webView, [webView firstChildFrame]), GetParam() == SiteIsolation::On);
    EXPECT_EQ([webView _findMatchRectsByFrameForTesting].count, 0u);

    find.findString(@"hello", overlayFindOptions);
    expectRectsInEachRoot(webView);
    EXPECT_EQ([webView _findMatchRectsByFrameForTesting].count, GetParam() == SiteIsolation::On ? 2u : 1u);

    find.hideFindUI();
    EXPECT_EQ([webView _findMatchRectsByFrameForTesting].count, 0u);
}

TEST(SiteIsolation, FindMatchRectsClearedWhenFrameCommitsInAnotherProcess)
{
    HTTPServer::ResponseMap resources;
    resources.add("/next"_s, HTTPResponse { "<p>next</p>"_s });
    RetainPtr configuration { configurationWithFindOverlayInUIProcess() };
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    FindTestPage page { FindTestFixtures::crossOriginChild(), SiteIsolation::On, configuration, WTF::move(resources) };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };
    auto [childFrame, mainFrameID, childFrameID, childHasOwnProcess] { firstChildFrameLayout(webView) };
    pid_t childProcessIdentifier { [childFrame _processIdentifier] };
    ASSERT_NE(childProcessIdentifier, 0);
    ASSERT_TRUE(childHasOwnProcess);

    find.findString(@"hello", overlayFindOptions);
    expectRectsInEachRoot(webView);

    RetainPtr navigationDelegate { adoptNS([TestNavigationDelegate new]) };
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    {
        StoppedProcess stoppedChild { childProcessIdentifier };
        [webView evaluateJavaScript:@"document.querySelector('iframe').src = 'https://c.com/next'" completionHandler:nil];
        [navigationDelegate waitForDidFinishLoadInSubframe];
        [webView waitForNextPresentationUpdate];

        RetainPtr committedChildFrame { [webView firstChildFrame] };
        EXPECT_EQ(frameIdentifier(committedChildFrame.get()), childFrameID);
        EXPECT_NE([committedChildFrame _processIdentifier], childProcessIdentifier);
        EXPECT_NULL(findMatchRectsEntry(webView, childFrameID));
        EXPECT_NULL(findMatchRectsEntry(webView, mainFrameID));
    }

    [webView waitForNextPresentationUpdate];
    EXPECT_NULL(findMatchRectsEntry(webView, childFrameID));
}

TEST_P(FindMatchRects, ClearedWhenFrameCommitsNewDocument)
{
    HTTPServer::ResponseMap resources;
    resources.add("/next"_s, HTTPResponse { "<p>other</p>"_s });
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithFindOverlayInUIProcess(), WTF::move(resources) };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };
    auto [childFrame, mainFrameID, childFrameID, childHasOwnProcess] { firstChildFrameLayout(webView) };
    pid_t childProcessIdentifier { [childFrame _processIdentifier] };
    EXPECT_EQ(childHasOwnProcess, GetParam() == SiteIsolation::On);

    RetainPtr navigationDelegate { adoptNS([TestNavigationDelegate new]) };
    [navigationDelegate allowAnyTLSCertificate];
    BlockPtr<void(WKNavigationResponsePolicy)> decideResponsePolicy;
    [navigationDelegate setDecidePolicyForNavigationResponse:makeBlockPtr([&](WKNavigationResponse *response, void (^decisionHandler)(WKNavigationResponsePolicy)) {
        if (response.isForMainFrame) {
            decisionHandler(WKNavigationResponsePolicyAllow);
            return;
        }
        decideResponsePolicy = makeBlockPtr(decisionHandler);
    }).get()];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView evaluateJavaScript:@"document.querySelector('iframe').src = 'https://b.com/next'" completionHandler:nil];
    ASSERT_TRUE(Util::waitFor([&] {
        return !!decideResponsePolicy;
    }));

    find.findString(@"hello", overlayFindOptions);
    expectRectsInEachRoot(webView);

    decideResponsePolicy(WKNavigationResponsePolicyAllow);
    [navigationDelegate waitForDidFinishLoadInSubframe];
    [webView waitForNextPresentationUpdate];

    RetainPtr committedChildFrame { [webView firstChildFrame] };
    EXPECT_EQ(frameIdentifier(committedChildFrame.get()), childFrameID);
    EXPECT_EQ([committedChildFrame _processIdentifier], childProcessIdentifier);
    EXPECT_WK_STREQ("other", [webView stringByEvaluatingJavaScript:@"document.body.textContent" inFrame:committedChildFrame.get()]);
    EXPECT_EQ(findMatchRects(webView, mainFrameID).size(), 1u);
    EXPECT_NULL(findMatchRectsEntry(webView, childFrameID));
}

TEST_P(FindMatchRects, ClearedWhenPageEntersBackForwardCache)
{
    // A navigation to another site moves the main frame to another process, and the page is suspended for that swap.
    for (NSString *navigationURL : @[ @"/next", @"https://c.com/next" ]) {
        SCOPED_TRACE(String { navigationURL });
        bool isSameSite { static_cast<bool>([navigationURL hasPrefix:@"/"]) };
        HTTPServer::ResponseMap resources;
        resources.add("/next"_s, HTTPResponse { "<p>next</p>"_s });
        FindTestPage page { FindTestFixtures::nestedABA(), GetParam(), configurationWithFindOverlayInUIProcess(), WTF::move(resources) };
        TestWKWebView *webView { page.webView() };
        ASSERT_TRUE([webView _isUsingBackForwardCache]);
        PrivateFindSPITester find { webView };

        RetainPtr mainFrame { [webView mainFrame] };
        RetainPtr childFrame { [mainFrame childFrames].firstObject };
        RetainPtr grandchildFrame { [childFrame childFrames].firstObject.info };
        uint64_t mainFrameID { frameIdentifier([mainFrame info]) };
        uint64_t childFrameID { frameIdentifier([childFrame info]) };
        uint64_t grandchildFrameID { frameIdentifier(grandchildFrame.get()) };
        pid_t mainFrameProcessIdentifier { [webView _webProcessIdentifier] };
        EXPECT_EQ([grandchildFrame _processIdentifier], mainFrameProcessIdentifier);
        [webView objectByEvaluatingJavaScript:@"window.loadedBeforeNavigation = true" inFrame:grandchildFrame.get()];

        find.findString(@"hello", overlayFindOptions);
        if (hasOwnProcess(webView, [childFrame info])) {
            EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 1));
            EXPECT_TRUE(waitForFindMatchRectCount(webView, childFrameID, 1));
            EXPECT_TRUE(waitForFindMatchRectCount(webView, grandchildFrameID, 1));
        } else
            EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 3));

        RetainPtr navigationDelegate { adoptNS([TestNavigationDelegate new]) };
        [navigationDelegate allowAnyTLSCertificate];
        [webView setNavigationDelegate:navigationDelegate.get()];
        [webView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", navigationURL] completionHandler:nil];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_EQ([webView _webProcessIdentifier] == mainFrameProcessIdentifier, isSameSite);

        [webView goBack];
        [navigationDelegate waitForDidFinishNavigation];
        ASSERT_TRUE(Util::waitFor([&] {
            return [[webView mainFrame].childFrames.firstObject childFrames].count == 1;
        }));
        EXPECT_EQ([webView _webProcessIdentifier], mainFrameProcessIdentifier);
        RetainPtr restoredGrandchildFrame { [[webView mainFrame].childFrames.firstObject childFrames].firstObject.info };
        EXPECT_EQ(frameIdentifier(restoredGrandchildFrame.get()), grandchildFrameID);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.loadedBeforeNavigation === true" inFrame:restoredGrandchildFrame.get()] boolValue]);

        [webView waitForNextPresentationUpdate];
        EXPECT_EQ([webView _findMatchRectsByFrameForTesting].count, 0u);
    }
}

TEST_P(FindMatchRects, NoPayloadWithoutShowOverlay)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    EXPECT_TRUE(find.findString(@"hello", static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowHighlight)).found);
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ([webView _findMatchRectsByFrameForTesting].count, 0u);

    find.findString(@"hello", overlayFindOptions);
    expectRectsInEachRoot(webView);
}

TEST_P(FindMatchRects, PayloadWithPreferenceOffOnlyWithSiteIsolation)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithFindOverlayInUIProcess(false) };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    EXPECT_TRUE(find.findString(@"hello", overlayFindOptions).found);
    if (GetParam() == SiteIsolation::On) {
        expectRectsInEachRoot(webView);
        return;
    }
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ([webView _findMatchRectsByFrameForTesting].count, 0u);
}

TEST_P(FindMatchRects, FromFindStringMatches)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    FindCAPITester find { webView };
    auto [childFrame, mainFrameID, childFrameID, childHasOwnProcess] { firstChildFrameLayout(webView) };
    EXPECT_EQ(childHasOwnProcess, GetParam() == SiteIsolation::On);

    find.findStringMatches(@"hello", kWKFindOptionsCaseInsensitive | kWKFindOptionsShowOverlay, 100);
    size_t expectedMainFrameRectCount { childHasOwnProcess ? 1u : 2u };
    EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, expectedMainFrameRectCount));
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(findMatchRects(webView, mainFrameID).size(), expectedMainFrameRectCount);
    if (childHasOwnProcess)
        EXPECT_TRUE(waitForFindMatchRectCount(webView, childFrameID, 1u));
    else
        EXPECT_NULL(findMatchRectsEntry(webView, childFrameID));
}

TEST_P(FindMatchRects, FromFindStringMatchesWhenOnlyChildMatches)
{
    FindTestPage page { FindTestFixtures::matchOnlyInChild(), GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    FindCAPITester find { webView };
    auto [childFrame, mainFrameID, childFrameID, childHasOwnProcess] { firstChildFrameLayout(webView) };
    EXPECT_EQ(childHasOwnProcess, GetParam() == SiteIsolation::On);

    find.findStringMatches(@"hello", kWKFindOptionsCaseInsensitive | kWKFindOptionsShowOverlay, 100);
    if (childHasOwnProcess) {
        EXPECT_TRUE(waitForFindMatchRectCount(webView, childFrameID, 1u));
        EXPECT_TRUE(Util::waitFor([&] {
            return !!findMatchRectsEntry(webView, mainFrameID)[@"remoteChildOrigins"][@(childFrameID)];
        }));
        EXPECT_TRUE(findMatchRects(webView, mainFrameID).isEmpty());

        // A right-to-left main frame wider than the view has a scroll origin which the child frame's origin includes.
        NSDictionary *layout { [webView objectByEvaluatingJavaScript:@"(() => {"
            "    document.documentElement.dir = 'rtl';"
            "    document.body.style.width = '2000px';"
            "    const root = document.documentElement;"
            "    const iframe = document.querySelector('iframe');"
            "    const iframeRect = iframe.getBoundingClientRect();"
            "    return { scrollOriginX: root.scrollWidth - root.clientWidth, x: iframeRect.left + iframe.clientLeft + scrollX, y: iframeRect.top + iframe.clientTop + scrollY };"
            "})()"] };
        CGFloat scrollOriginX { [layout[@"scrollOriginX"] doubleValue] };
        EXPECT_GT(scrollOriginX, 0);
        CGPoint expectedOrigin { [layout[@"x"] doubleValue] + scrollOriginX, [layout[@"y"] doubleValue] };
        EXPECT_TRUE(Util::waitFor([&] {
            NSValue *origin { findMatchRectsEntry(webView, mainFrameID)[@"remoteChildOrigins"][@(childFrameID)] };
            return origin && std::abs(origin.pointValue.x - expectedOrigin.x) <= 1 && std::abs(origin.pointValue.y - expectedOrigin.y) <= 1;
        }));
    } else {
        EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 1u));
        EXPECT_NULL(findMatchRectsEntry(webView, childFrameID));
    }
}

TEST_P(FindMatchRects, FromFindStringMatchesReplaceOlderQueryRects)
{
    FindTestPage page { { .body = "<p>hello t</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s } } }, GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    FindCAPITester find { webView };
    auto [childFrame, mainFrameID, childFrameID, childHasOwnProcess] { firstChildFrameLayout(webView) };
    EXPECT_EQ(childHasOwnProcess, GetParam() == SiteIsolation::On);

    find.findString(@"hello", kWKFindOptionsCaseInsensitive | kWKFindOptionsWrapAround | kWKFindOptionsShowOverlay);
    expectRectsInEachRoot(webView);

    find.findStringMatches(@"hello t", kWKFindOptionsCaseInsensitive | kWKFindOptionsShowOverlay | kWKFindOptionsShowFindIndicator);
    EXPECT_TRUE(Util::waitFor([&] {
        return !findMatchRectsEntry(webView, childFrameID);
    }));
    EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 1u));
}

static void checkFindMatchRectsUnderMagnification(SiteIsolation siteIsolation, bool usesDelegatedPageScaling)
{
    RetainPtr configuration { configurationWithFindOverlayInUIProcess() };
    setFeatureEnabled(configuration.get(), @"UnifiedMacZoomEnabled", usesDelegatedPageScaling);
    FrameSpec root {
        .body = "<body style='margin: 0'><p id='match' style='position: absolute; left: 20px; top: 40px; margin: 0'>hello</p>"_s,
        .children = { {
            .host = "b.com"_s,
            .body = "<body style='margin: 0'><p style='position: absolute; left: 10px; top: 30px; margin: 0'>hello</p>"_s,
            .iframeAttributes = "style='position: absolute; left: 100px; top: 200px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
    FindTestPage page { root, siteIsolation, configuration };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };
    auto [childFrame, mainFrameID, childFrameID, childHasOwnProcess] { firstChildFrameLayout(webView) };

    find.findString(@"hello", overlayFindOptions);
    EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, childHasOwnProcess ? 1 : 2));
    if (childHasOwnProcess)
        EXPECT_TRUE(waitForFindMatchRectCount(webView, childFrameID, 1));
    auto mainRectsBeforeScale { findMatchRects(webView, mainFrameID) };
    CGRect childRectBeforeScale { childHasOwnProcess ? firstFindMatchRect(webView, childFrameID) : CGRectNull };

    [webView setAllowsMagnification:YES];
    [webView setMagnification:2 centeredAtPoint:CGPointZero];
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ([webView magnification], 2);

    CGFloat mainRootScale { usesDelegatedPageScaling ? 1. : 2. };
    auto scaledMainRects { [&mainRectsBeforeScale, mainRootScale](CGFloat offset) {
        return WTF::map(mainRectsBeforeScale, [&](CGRect rect) {
            return CGRectApplyAffineTransform(std::abs(CGRectGetMinX(rect) - 20) <= 1 ? CGRectOffset(rect, 0, offset) : rect, CGAffineTransformMakeScale(mainRootScale, mainRootScale));
        });
    } };
    EXPECT_TRUE(Util::waitFor([&] {
        return std::ranges::equal(findMatchRects(webView, mainFrameID), scaledMainRects(0), rectsAreNearlyEqual);
    }));
    if (childHasOwnProcess)
        EXPECT_TRUE(rectsAreNearlyEqual(firstFindMatchRect(webView, childFrameID), childRectBeforeScale));

    [webView objectByEvaluatingJavaScript:@"document.getElementById('match').style.top = '140px'"];
    [webView waitForNextPresentationUpdate];
    auto expectedMainRects { scaledMainRects(100) };
    std::ranges::sort(expectedMainRects, [](const CGRect& a, const CGRect& b) {
        return std::pair { CGRectGetMinY(a), CGRectGetMinX(a) } < std::pair { CGRectGetMinY(b), CGRectGetMinX(b) };
    });
    EXPECT_TRUE(std::ranges::equal(findMatchRects(webView, mainFrameID), expectedMainRects, rectsAreNearlyEqual));
    if (childHasOwnProcess)
        EXPECT_TRUE(rectsAreNearlyEqual(firstFindMatchRect(webView, childFrameID), childRectBeforeScale));
}

TEST_P(FindMatchRects, UnderMagnificationWithDelegatedPageScaling)
{
    checkFindMatchRectsUnderMagnification(GetParam(), true);
}

TEST_P(FindMatchRects, UnderMagnificationWithoutDelegatedPageScaling)
{
    checkFindMatchRectsUnderMagnification(GetParam(), false);
}

TEST(SiteIsolation, FindMatchRectsClearedOnProcessExit)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), SiteIsolation::On, configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };
    auto [childFrame, mainFrameID, childFrameID, childHasOwnProcess] { firstChildFrameLayout(webView) };
    pid_t childProcessIdentifier { [childFrame _processIdentifier] };
    ASSERT_NE(childProcessIdentifier, 0);
    ASSERT_TRUE(childHasOwnProcess);

    find.findString(@"hello", overlayFindOptions);
    expectRectsInEachRoot(webView);

    kill(childProcessIdentifier, SIGKILL);
    while (!kill(childProcessIdentifier, 0))
        Util::spinRunLoop();
    [webView waitForNextPresentationUpdate];

    EXPECT_TRUE(Util::waitFor([&] {
        return !findMatchRectsEntry(webView, childFrameID);
    }));
    EXPECT_EQ(findMatchRects(webView, mainFrameID).size(), 1u);
}

TEST_P(FindMatchRects, ClearedOnFrameRemoval)
{
    FindTestPage page { FindTestFixtures::nestedABA(), GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    RetainPtr mainFrame { [webView mainFrame] };
    RetainPtr childFrame { [mainFrame childFrames].firstObject };
    RetainPtr grandchildFrame { [childFrame childFrames].firstObject };
    uint64_t mainFrameID { frameIdentifier([mainFrame info]) };
    uint64_t childFrameID { frameIdentifier([childFrame info]) };
    uint64_t grandchildFrameID { frameIdentifier([grandchildFrame info]) };
    bool childHasOwnProcess { hasOwnProcess(webView, [childFrame info]) };
    EXPECT_EQ([mainFrame info]._processIdentifier, [grandchildFrame info]._processIdentifier);

    find.findString(@"hello", overlayFindOptions);
    if (childHasOwnProcess) {
        EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 1));
        EXPECT_TRUE(waitForFindMatchRectCount(webView, childFrameID, 1));
        EXPECT_TRUE(waitForFindMatchRectCount(webView, grandchildFrameID, 1));
    } else
        EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 3));
    EXPECT_EQ([webView _findMatchRectsByFrameForTesting].count, childHasOwnProcess ? 3u : 1u);

    [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').remove()" inFrame:[childFrame info]];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView mainFrame].childFrames.firstObject.childFrames.count;
    }));
    [webView waitForNextPresentationUpdate];

    EXPECT_NULL(findMatchRectsEntry(webView, grandchildFrameID));
    if (childHasOwnProcess) {
        EXPECT_EQ(findMatchRects(webView, mainFrameID).size(), 1u);
        EXPECT_EQ(findMatchRects(webView, childFrameID).size(), 1u);
    } else
        EXPECT_EQ(findMatchRects(webView, mainFrameID).size(), 2u);
}

TEST(SiteIsolation, FindMatchRectsIncludeScrollOrigin)
{
    FrameSpec root {
        .body = "<p>main</p>"_s,
        .children = { {
            .host = "b.com"_s,
            .body = "<html dir='rtl'><body style='margin: 0'><div style='width: 1000px; text-align: left'>hello</div><p style='margin: 0'>hello</p></body></html>"_s,
            .iframeAttributes = "style='width: 400px; height: 300px; border: none'"_s,
        } },
    };
    FindTestPage page { root, SiteIsolation::On, configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    RetainPtr childFrame { [webView firstChildFrame] };
    uint64_t childFrameID { frameIdentifier(childFrame.get()) };

    find.findString(@"hello", overlayFindOptions);
    EXPECT_TRUE(waitForFindMatchRectCount(webView, childFrameID, 2));

    NSDictionary *layout { [webView objectByEvaluatingJavaScript:@"(() => {"
        "    const matchLefts = [];"
        "    const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);"
        "    while (walker.nextNode()) {"
        "        const offset = walker.currentNode.data.indexOf('hello');"
        "        if (offset < 0)"
        "            continue;"
        "        const range = document.createRange();"
        "        range.setStart(walker.currentNode, offset);"
        "        range.setEnd(walker.currentNode, offset + 5);"
        "        matchLefts.push(range.getBoundingClientRect().left + scrollX);"
        "    }"
        "    const root = document.documentElement;"
        "    return { scrollOriginX: root.scrollWidth - root.clientWidth, matchLefts };"
        "})()" inFrame:childFrame.get()] };
    CGFloat scrollOriginX { [layout[@"scrollOriginX"] doubleValue] };
    NSArray<NSNumber *> *matchLefts { layout[@"matchLefts"] };
    EXPECT_EQ(scrollOriginX, 600);
    ASSERT_EQ(matchLefts.count, 2u);
    EXPECT_NEAR(matchLefts[0].doubleValue, -600, 1);

    auto rects { findMatchRects(webView, childFrameID) };
    ASSERT_EQ(rects.size(), 2u);
    for (size_t i = 0; i < rects.size(); ++i)
        EXPECT_NEAR(CGRectGetMinX(rects[i]), matchLefts[i].doubleValue + scrollOriginX, 1) << i;
}

TEST_P(FindMatchRects, SentOnlyWhenChanged)
{
    FrameSpec root {
        .body = "<p>hello</p><div id='moving' style='position: absolute; left: 0; top: 500px; width: 20px; height: 20px; background-color: blue'></div>"_s,
        .children = { {
            .host = "b.com"_s,
            .body = "<p>hello</p><div id='moving' style='position: absolute; left: 0; top: 100px; width: 20px; height: 20px; background-color: blue'></div>"_s,
        } },
    };
    FindTestPage page { root, GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    RetainPtr mainFrame { [webView mainFrame] };
    RetainPtr childFrame { [mainFrame childFrames].firstObject.info };
    Vector<std::pair<uint64_t, size_t>> rootsAndRectCounts;
    if (hasOwnProcess(webView, childFrame.get()))
        rootsAndRectCounts = { { frameIdentifier([mainFrame info]), 1 }, { frameIdentifier(childFrame.get()), 1 } };
    else
        rootsAndRectCounts = { { frameIdentifier([mainFrame info]), 2 } };

    find.findString(@"hello", overlayFindOptions);
    for (auto [frameID, rectCount] : rootsAndRectCounts)
        EXPECT_TRUE(waitForFindMatchRectCount(webView, frameID, rectCount));
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
    for (auto& rootAndRectCount : rootsAndRectCounts)
        EXPECT_GT(findMatchRectsGeneration(webView, rootAndRectCount.first), 0u);
    auto receivedCounts { rootsAndRectCounts.map([&](auto& rootAndRectCount) {
        return receivedFindOverlayDataCount(webView, rootAndRectCount.first);
    }) };

    unsigned long updatesWithLayerChanges { [webView _countOfUpdatesWithLayerChanges] };
    for (unsigned step = 1; step <= 10; ++step) {
        RetainPtr script { [NSString stringWithFormat:@"document.getElementById('moving').style.left = '%upx'", step * 10] };
        [webView objectByEvaluatingJavaScript:script.get()];
        [webView objectByEvaluatingJavaScript:script.get() inFrame:childFrame.get()];
        [webView waitForNextPresentationUpdate];
    }
    EXPECT_GE([webView _countOfUpdatesWithLayerChanges], updatesWithLayerChanges + (rootsAndRectCounts.size() > 1 ? 20 : 10));

    for (size_t index = 0; index < rootsAndRectCounts.size(); ++index) {
        auto [frameID, rectCount] { rootsAndRectCounts[index] };
        EXPECT_EQ(receivedFindOverlayDataCount(webView, frameID), receivedCounts[index]) << index;
        EXPECT_EQ(findMatchRects(webView, frameID).size(), rectCount) << index;
    }
}

TEST_P(FindMatchRects, NotResentWhenMarkedAgain)
{
    static constexpr auto paragraphsScript { "<body style='margin: 0'><script>function addParagraphs(count) { for (let i = 0; i < count; ++i) document.body.appendChild(document.createElement('p')).textContent = 'hello'; } "_s };
    FrameSpec root {
        .body = "<p>nothing here</p>"_s,
        .children = {
            { .host = "b.com"_s, .body = makeString(paragraphsScript, "addParagraphs(3);</script>"_s), .iframeAttributes = "style='height: 300px'"_s },
            { .host = "c.com"_s, .body = makeString(paragraphsScript, "addParagraphs(4);</script>"_s), .iframeAttributes = "style='height: 300px'"_s },
            { .host = "d.com"_s, .body = makeString(paragraphsScript, "addParagraphs(5);</script>"_s), .iframeAttributes = "style='height: 300px'"_s },
        },
    };
    FindTestPage page { root, GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    RetainPtr mainFrame { [webView mainFrame] };
    Vector<std::pair<uint64_t, size_t>> rootsAndRectCounts;
    if (GetParam() == SiteIsolation::On) {
        size_t rectCount { 3 };
        for (_WKFrameTreeNode *childFrame in [mainFrame childFrames])
            rootsAndRectCounts.append({ frameIdentifier(childFrame.info), rectCount++ });
    } else
        rootsAndRectCounts.append({ frameIdentifier([mainFrame info]), 12 });

    find.findString(@"hello", overlayFindOptions);
    for (auto [frameID, rectCount] : rootsAndRectCounts)
        EXPECT_TRUE(waitForFindMatchRectCount(webView, frameID, rectCount));
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
    auto receivedCounts { rootsAndRectCounts.map([&](auto& rootAndRectCount) {
        return receivedFindOverlayDataCount(webView, rootAndRectCount.first);
    }) };

    for (unsigned iteration = 0; iteration < 3; ++iteration) {
        find.findString(@"hello", overlayFindOptions);
        [webView waitForNextPresentationUpdate];
        [webView waitForNextPresentationUpdate];
        for (size_t index = 0; index < rootsAndRectCounts.size(); ++index) {
            auto [frameID, rectCount] { rootsAndRectCounts[index] };
            EXPECT_EQ(receivedFindOverlayDataCount(webView, frameID), receivedCounts[index]) << iteration << ' ' << index;
            auto rects { findMatchRectsInPayloadOrder(webView, frameID) };
            EXPECT_EQ(rects.size(), rectCount) << iteration << ' ' << index;
            EXPECT_TRUE(std::ranges::is_sorted(rects, { }, [](const CGRect& rect) {
                return std::pair { CGRectGetMinY(rect), CGRectGetMinX(rect) };
            })) << iteration << ' ' << index;
        }
    }
}

static constexpr auto addMatchesScript { "function addMatches(element, count) { for (let i = 0; i < count; i += 4) element.appendChild(document.createElement('span')).textContent = 'qq '.repeat(4); }"_s };

static NSArray<NSArray<NSNumber *> *> *visibleMatchCenters(TestWKWebView *webView, WKFrameInfo *frame, NSString *elementID)
{
    return [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"(() => {"
        "    const walker = document.createTreeWalker(document.getElementById('%@'), NodeFilter.SHOW_TEXT);"
        "    const root = document.documentElement;"
        "    const centers = [];"
        "    for (let text = walker.nextNode(); text; text = walker.nextNode()) {"
        "        for (let offset = text.data.indexOf('qq'); offset >= 0; offset = text.data.indexOf('qq', offset + 2)) {"
        "            const range = document.createRange();"
        "            range.setStart(text, offset);"
        "            range.setEnd(text, offset + 2);"
        "            const rect = range.getBoundingClientRect();"
        "            const x = rect.left + rect.width / 2;"
        "            const y = rect.top + rect.height / 2;"
        "            if (x >= 0 && x < root.clientWidth && y >= 0 && y < root.clientHeight)"
        "                centers.push([x + scrollX, y + scrollY]);"
        "        }"
        "    }"
        "    return centers;"
        "})()", elementID] inFrame:frame];
}

static size_t visibleMatchCountWithoutRect(NSArray<NSArray<NSNumber *> *> *centers, const Vector<CGRect>& rects)
{
    size_t count { 0 };
    for (NSArray<NSNumber *> *center in centers) {
        CGPoint point { center[0].doubleValue, center[1].doubleValue };
        if (!std::ranges::any_of(rects, [&](const CGRect& rect) { return CGRectContainsPoint(rect, point); }))
            ++count;
    }
    return count;
}

TEST(SiteIsolation, FindMatchRectsTruncationKeepsVisibleMatches)
{
    FrameSpec root {
        .body = "<p>nothing here</p>"_s,
        .children = { {
            .host = "b.com"_s,
            .body = makeString("<body style='margin: 0; font: 20px/24px monospace'><p id='text' style='margin: 0'></p><div style='height: 30000px'></div><p id='more' style='margin: 0'></p><script>"_s, addMatchesScript, " addMatches(text, 8192); addMatches(more, 100);</script></body>"_s),
            .iframeAttributes = "style='width: 400px; height: 300px; border: none'"_s,
        } },
    };
    FindTestPage page { root, SiteIsolation::On, configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    RetainPtr childFrame { [webView firstChildFrame] };
    uint64_t childFrameID { frameIdentifier(childFrame.get()) };
    pid_t childProcessIdentifier { [childFrame _processIdentifier] };
    ASSERT_NE(childProcessIdentifier, 0);
    EXPECT_NE([webView mainFrame].info._processIdentifier, childProcessIdentifier);

    EXPECT_GT([[webView objectByEvaluatingJavaScript:@"scrollTo(0, document.documentElement.scrollHeight); scrollY" inFrame:childFrame.get()] doubleValue], 0);

    EXPECT_EQ(find.countStringMatches(@"qq", _WKFindOptionsShowOverlay, 20000), 8292u);
    EXPECT_TRUE(waitForFindMatchRectCount(webView, childFrameID, 8192));
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, childProcessIdentifier);
    EXPECT_FALSE(kill(childProcessIdentifier, 0));

    // The visible matches come after the first 8192 in document order.
    RetainPtr centersAtBottom { visibleMatchCenters(webView, childFrame.get(), @"more") };
    EXPECT_GT([centersAtBottom count], 0u);
    EXPECT_EQ(visibleMatchCountWithoutRect(centersAtBottom.get(), findMatchRects(webView, childFrameID)), 0u);

    unsigned receivedCountAtTop { 0 };
    Vector<CGRect> rectsAtTop;
    for (unsigned scrollY : { 0, 2000, 4000 }) {
        SCOPED_TRACE(scrollY);
        RetainPtr script { [NSString stringWithFormat:@"scrollTo(0, %u); scrollY", scrollY] };
        EXPECT_EQ([[webView objectByEvaluatingJavaScript:script.get() inFrame:childFrame.get()] unsignedIntValue], scrollY);
        [webView waitForNextPresentationUpdate];
        auto rects { findMatchRects(webView, childFrameID) };
        EXPECT_EQ(rects.size(), 8192u);
        RetainPtr centers { visibleMatchCenters(webView, childFrame.get(), @"text") };
        EXPECT_GT([centers count], 0u);
        EXPECT_EQ(visibleMatchCountWithoutRect(centers.get(), rects), 0u);
        if (!scrollY) {
            receivedCountAtTop = receivedFindOverlayDataCount(webView, childFrameID);
            rectsAtTop = WTF::move(rects);
            continue;
        }
        // The same matches stay farthest from the visible rect, so the truncated set is not sent again.
        EXPECT_EQ(receivedFindOverlayDataCount(webView, childFrameID), receivedCountAtTop);
        EXPECT_TRUE(std::ranges::equal(rects, rectsAtTop, CGRectEqualToRect));
    }
}

TEST_P(FindMatchRects, FollowSameSiteChildScroll)
{
    FrameSpec root {
        .body = "<body style='margin: 0'><p style='position: absolute; left: 20px; top: 40px; margin: 0'>hello</p>"_s,
        .children = { {
            .body = "<body style='margin: 0; height: 2000px'><p style='position: absolute; left: 10px; top: 150px; margin: 0'>hello</p>"_s,
            .iframeAttributes = "style='position: absolute; left: 100px; top: 200px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
    FindTestPage page { root, GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    RetainPtr mainFrame { [webView mainFrame] };
    RetainPtr childFrame { [mainFrame childFrames].firstObject.info };
    uint64_t mainFrameID { frameIdentifier([mainFrame info]) };
    uint64_t childFrameID { frameIdentifier(childFrame.get()) };
    EXPECT_FALSE(hasOwnProcess(webView, childFrame.get()));

    find.findString(@"hello", overlayFindOptions);
    EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 2));
    EXPECT_NULL(findMatchRectsEntry(webView, childFrameID));
    auto rectsBeforeScroll { findMatchRects(webView, mainFrameID) };
    ASSERT_EQ(rectsBeforeScroll.size(), 2u);
    EXPECT_NEAR(CGRectGetMinX(rectsBeforeScroll[1]), 110, 1);
    EXPECT_NEAR(CGRectGetMinY(rectsBeforeScroll[1]), 350, 2);

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollTo(0, 100); scrollY" inFrame:childFrame.get()] intValue], 100);
    [webView waitForNextPresentationUpdate];

    auto rectsAfterScroll { findMatchRects(webView, mainFrameID) };
    ASSERT_EQ(rectsAfterScroll.size(), 2u);
    EXPECT_TRUE(rectsAreNearlyEqual(rectsAfterScroll[0], rectsBeforeScroll[0]));
    EXPECT_TRUE(rectsAreNearlyEqual(rectsAfterScroll[1], CGRectOffset(rectsBeforeScroll[1], 0, -100)));
}

TEST_P(FindMatchRects, FollowMovedSameSiteIframe)
{
    // The main frame has no match, so a layout that moves the iframe invalidates no marker rects.
    FrameSpec root {
        .body = "<body style='margin: 0'><p style='position: absolute; left: 20px; top: 40px; margin: 0'>world</p>"_s,
        .children = { {
            .body = "<body style='margin: 0'><p style='position: absolute; left: 10px; top: 30px; margin: 0'>hello</p>"_s,
            .iframeAttributes = "style='position: absolute; left: 100px; top: 200px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
    FindTestPage page { root, GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    RetainPtr mainFrame { [webView mainFrame] };
    RetainPtr childFrame { [mainFrame childFrames].firstObject.info };
    uint64_t mainFrameID { frameIdentifier([mainFrame info]) };
    uint64_t childFrameID { frameIdentifier(childFrame.get()) };
    EXPECT_FALSE(hasOwnProcess(webView, childFrame.get()));

    find.findString(@"hello", overlayFindOptions);
    EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 1));
    EXPECT_NULL(findMatchRectsEntry(webView, childFrameID));
    CGRect rectBeforeMove { firstFindMatchRect(webView, mainFrameID) };
    EXPECT_NEAR(CGRectGetMinX(rectBeforeMove), 110, 1);
    EXPECT_NEAR(CGRectGetMinY(rectBeforeMove), 230, 2);

    [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').style.top = '300px'; document.body.offsetHeight"];
    [webView waitForNextPresentationUpdate];

    auto rectsAfterMove { findMatchRects(webView, mainFrameID) };
    ASSERT_EQ(rectsAfterMove.size(), 1u);
    EXPECT_TRUE(rectsAreNearlyEqual(rectsAfterMove[0], CGRectOffset(rectBeforeMove, 0, 100)));
}

TEST_P(FindMatchRects, FollowSameSiteIframeScrolledIntoView)
{
    // The main frame has no match, so its scroll invalidates no marker rects.
    FrameSpec root {
        .body = "<body style='margin: 0; height: 3000px'><p style='position: absolute; left: 20px; top: 40px; margin: 0'>world</p>"_s,
        .children = { {
            .body = "<body style='margin: 0'><p style='position: absolute; left: 10px; top: 250px; margin: 0'>hello</p>"_s,
            .iframeAttributes = "style='position: absolute; left: 100px; top: 400px; width: 400px; height: 300px; border: none'"_s,
        } },
    };
    FindTestPage page { root, GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    RetainPtr mainFrame { [webView mainFrame] };
    uint64_t mainFrameID { frameIdentifier([mainFrame info]) };
    EXPECT_FALSE(hasOwnProcess(webView, [mainFrame childFrames].firstObject.info));

    EXPECT_EQ(find.countStringMatches(@"hello", static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay)), 1u);
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(findMatchRects(webView, mainFrameID).isEmpty());

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollTo(0, 200); scrollY"] intValue], 200);
    EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 1));
    CGRect rect { firstFindMatchRect(webView, mainFrameID) };
    EXPECT_NEAR(CGRectGetMinX(rect), 110, 1);
    EXPECT_NEAR(CGRectGetMinY(rect), 650, 2);
}

// The root frame scrolls down and the child frame scrolls up by the same amount, so the child frame's clip and view origin
// stay the same while the match moves down in the root frame.
TEST_P(FindMatchRects, FollowSameSiteChildScrollWithOppositeRootScroll)
{
    FrameSpec root {
        .body = "<body style='margin: 0; height: 3000px'><p style='position: absolute; left: 20px; top: 40px; margin: 0'>world</p>"_s,
        .children = { {
            .body = "<body style='margin: 0; height: 4000px'><p style='position: absolute; left: 10px; top: 1000px; margin: 0'>hello</p>"_s,
            .iframeAttributes = "style='position: absolute; left: 100px; top: 100px; width: 400px; height: 2000px; border: none'"_s,
        } },
    };
    FindTestPage page { root, GetParam(), configurationWithFindOverlayInUIProcess() };
    TestWKWebView *webView { page.webView() };
    PrivateFindSPITester find { webView };

    RetainPtr mainFrame { [webView mainFrame] };
    RetainPtr childFrame { [mainFrame childFrames].firstObject.info };
    uint64_t mainFrameID { frameIdentifier([mainFrame info]) };
    EXPECT_FALSE(hasOwnProcess(webView, childFrame.get()));

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollTo(0, 500); document.querySelector('iframe').contentWindow.scrollTo(0, 500); scrollY + document.querySelector('iframe').contentWindow.scrollY"] intValue], 1000);
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ(find.countStringMatches(@"hello", static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsShowOverlay)), 1u);
    EXPECT_TRUE(waitForFindMatchRectCount(webView, mainFrameID, 1));
    CGRect rectBefore { firstFindMatchRect(webView, mainFrameID) };
    EXPECT_NEAR(CGRectGetMinX(rectBefore), 110, 1);
    EXPECT_NEAR(CGRectGetMinY(rectBefore), 600, 2);

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollBy(0, 100); document.querySelector('iframe').contentWindow.scrollBy(0, -100); scrollY * 10000 + document.querySelector('iframe').contentWindow.scrollY"] intValue], 6000400);
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];

    auto rectsAfter { findMatchRects(webView, mainFrameID) };
    ASSERT_EQ(rectsAfter.size(), 1u);
    EXPECT_NEAR(CGRectGetMinX(rectsAfter[0]), 110, 1);
    EXPECT_NEAR(CGRectGetMinY(rectsAfter[0]), 700, 2);
}

} // namespace TestWebKitAPI

#endif // PLATFORM(MAC)
