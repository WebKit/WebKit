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
#import "Helpers/cocoa/PublicFindAPITester.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKPreferences.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFindDelegate.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <wtf/BlockPtr.h>

#if PLATFORM(MAC)
#import "Helpers/cocoa/CGImagePixelReader.h"
#import <WebCore/Color.h>
#import <WebKit/WKPage.h>
#endif

@class FindAcrossFramesFindDelegate;

#if PLATFORM(MAC)
@interface WKWebView ()
- (WKPageRef)_pageForTesting;
@end
#endif

namespace TestWebKitAPI {

class FindAcrossFrames : public ::testing::TestWithParam<SiteIsolation> {
public:
    struct Callback {
        String string;
        bool found { false };
        NSUInteger matchCount { 0 };
        NSInteger matchIndex { 0 };
    };

protected:
    static constexpr auto safariFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowFindIndicator | _WKFindOptionsDetermineMatchIndex | _WKFindOptionsShowOverlay) };
    static constexpr auto highlightFindOptions { static_cast<_WKFindOptions>(_WKFindOptionsCaseInsensitive | _WKFindOptionsWrapAround | _WKFindOptionsShowHighlight) };

    static RetainPtr<WKWebViewConfiguration> configurationWithInternals()
    {
        return [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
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

    static unsigned textMatchMarkerCount(TestWKWebView *webView, const Vector<unsigned>& path)
    {
        return textMatchMarkerCountInFrame(webView, frameInfo(webView, path).get());
    }

    static int selectedParagraphIndex(TestWKWebView *webView, WKFrameInfo *frame)
    {
        return [[webView objectByEvaluatingJavaScript:@"[...document.querySelectorAll('p')].indexOf(getSelection().anchorNode?.parentElement)" inFrame:frame] intValue];
    }

    static bool waitForFindCallbacks(FindAcrossFramesFindDelegate *, size_t count);

#if PLATFORM(MAC)
    static constexpr WKFindOptions findStringMatchesOptions { kWKFindOptionsCaseInsensitive | kWKFindOptionsShowOverlay | kWKFindOptionsShowFindIndicator };

    static void findStringMatches(TestWKWebView *webView, NSString *string, WKFindOptions options = findStringMatchesOptions)
    {
        WKPageFindStringMatches([webView _pageForTesting], Util::toWK(string).get(), options, 1000);
    }

    static void clickAtPoint(TestWKWebView *webView, CGPoint pointInView)
    {
        [webView sendClickAtPoint:[webView convertPoint:pointInView toView:nil]];
        [webView waitForPendingMouseEvents];
    }

    static CGRect textRectInView(TestWKWebView *webView, const Vector<unsigned>& path, NSString *text)
    {
        EXPECT_LE(path.size(), 1u);
        NSString *script { [NSString stringWithFormat:@"(() => {"
            "    const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);"
            "    while (walker.nextNode()) {"
            "        const offset = walker.currentNode.data.indexOf('%@');"
            "        if (offset < 0)"
            "            continue;"
            "        const range = document.createRange();"
            "        range.setStart(walker.currentNode, offset);"
            "        range.setEnd(walker.currentNode, offset + %lu);"
            "        const rect = range.getBoundingClientRect();"
            "        return [rect.left, rect.top, rect.width, rect.height];"
            "    }"
            "    return [0, 0, 0, 0];"
            "})()", text, static_cast<unsigned long>(text.length)] };
        NSArray<NSNumber *> *rect { [webView objectByEvaluatingJavaScript:script inFrame:frameInfo(webView, path).get()] };
        CGRect result { CGRectMake(rect[0].doubleValue, rect[1].doubleValue, rect[2].doubleValue, rect[3].doubleValue) };
        if (path.isEmpty())
            return result;

        NSArray<NSNumber *> *origin { [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"(() => {"
            "    const iframe = document.querySelectorAll('iframe')[%u];"
            "    const rect = iframe.getBoundingClientRect();"
            "    return [rect.left + iframe.clientLeft, rect.top + iframe.clientTop];"
            "})()", path[0]]] };
        return CGRectOffset(result, origin[0].doubleValue, origin[1].doubleValue);
    }

    // textSearchHighlightColor keeps red well above blue, unlike text, the selection and the find overlay.
    // Returns std::nullopt if the window server has not drawn the window yet.
    static std::optional<unsigned> yellowPixelCount(TestWKWebView *webView, CGRect rectInView)
    {
        [webView waitForWindowRendering];
        RetainPtr snapshot { adoptNS([webView _windowSnapshotInRect:CGRectNull withOptions:0]) };
        RetainPtr image { [snapshot CGImageForProposedRect:nil context:nil hints:nil] };
        if (!image)
            return std::nullopt;

        CGImagePixelReader reader { image.get() };
        if (reader.isTransparentBlack(reader.width() / 2, reader.height() / 2))
            return std::nullopt;
        NSRect windowFrame { [webView window].frame };
        double scale { reader.width() / NSWidth(windowFrame) };
        NSPoint topLeftInWindow { [webView convertPoint:rectInView.origin toView:nil] };
        long left { std::lround(topLeftInWindow.x * scale) };
        long top { std::lround((NSHeight(windowFrame) - topLeftInWindow.y) * scale) };
        long right { left + std::lround(CGRectGetWidth(rectInView) * scale) };
        long bottom { top + std::lround(CGRectGetHeight(rectInView) * scale) };

        unsigned count { 0 };
        for (long y = std::max(top, 0l); y < std::min(bottom, static_cast<long>(reader.height())); ++y) {
            for (long x = std::max(left, 0l); x < std::min(right, static_cast<long>(reader.width())); ++x) {
                auto color { reader.at(static_cast<unsigned>(x), static_cast<unsigned>(y)).tryGetAsSRGBABytes() };
                if (!color)
                    continue;
                auto resolvedColor { color->resolved() };
                if (resolvedColor.red >= 150 && resolvedColor.red - resolvedColor.blue >= 60)
                    ++count;
            }
        }
        return count;
    }

    // A capture can show an earlier commit.
    static bool showsYellowPixels(TestWKWebView *webView, CGRect rectInView)
    {
        return Util::waitFor([&] {
            return yellowPixelCount(webView, rectInView).value_or(0) > 0;
        }, 20);
    }

    static bool showsNoYellowPixels(TestWKWebView *webView, CGRect rectInView)
    {
        return Util::waitFor([&] {
            return yellowPixelCount(webView, rectInView) == 0u;
        }, 20);
    }

    enum class RequestAfterFindStringMatches : bool { CountWithHighlight, FindStringMatchesWithoutFindUI };
    static void checkFindStringMatchesFollowedBy(SiteIsolation, RequestAfterFindStringMatches);
#endif
};

} // namespace TestWebKitAPI

@interface FindAcrossFramesFindDelegate : NSObject <_WKFindDelegate>
- (const Vector<TestWebKitAPI::FindAcrossFrames::Callback>&)callbacks;
@end

@implementation FindAcrossFramesFindDelegate {
    Vector<TestWebKitAPI::FindAcrossFrames::Callback> _callbacks;
}

- (const Vector<TestWebKitAPI::FindAcrossFrames::Callback>&)callbacks
{
    return _callbacks;
}

- (void)_webView:(WKWebView *)webView didFindMatches:(NSUInteger)matches forString:(NSString *)string withMatchIndex:(NSInteger)matchIndex
{
    _callbacks.append({ string, true, matches, matchIndex });
}

- (void)_webView:(WKWebView *)webView didFailToFindString:(NSString *)string
{
    _callbacks.append({ string, false, 0, 0 });
}

@end

namespace TestWebKitAPI {

bool FindAcrossFrames::waitForFindCallbacks(FindAcrossFramesFindDelegate *delegate, size_t count)
{
    return Util::waitFor([&] {
        return [delegate callbacks].size() >= count;
    });
}

INSTANTIATE_TEST_SUITE_P(FindInPage, FindAcrossFrames, testing::Values(SiteIsolation::Off, SiteIsolation::On), [](auto& info) {
    return std::string { info.param == SiteIsolation::On ? "SiteIsolation" : "NoSiteIsolation" };
});

TEST_P(FindAcrossFrames, HideFindUIDuringFindClearsHighlightsInEveryFrame)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    auto before { FindStateSnapshot::capture(webView) };
    EXPECT_EQ(before.framesWithSelection(), Vector<Vector<unsigned>> { { } });
#if PLATFORM(MAC)
    CGRect mainMatchRect { textRectInView(webView, { }, @"hello") };
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(showsYellowPixels(webView, mainMatchRect));
#endif

    pid_t childProcessIdentifier { processIdentifier(webView, { 0 }) };
    bool childHasOwnProcess { childProcessIdentifier != processIdentifier(webView, { }) };
    {
        std::optional<StoppedProcess> stoppedChild;
        if (childHasOwnProcess)
            stoppedChild.emplace(childProcessIdentifier);
        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
        [webView _hideFindUI];
    }
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));

    auto& callbacks { [findDelegate callbacks] };
    EXPECT_TRUE(callbacks[0].found);
    EXPECT_EQ(callbacks[0].matchIndex, 0);
    EXPECT_WK_STREQ("hello", callbacks[1].string);
    EXPECT_TRUE(callbacks[1].found);
    EXPECT_EQ(callbacks[1].matchCount, 2u);
    EXPECT_EQ(callbacks[1].matchIndex, 1);

    auto after { FindStateSnapshot::capture(webView) };
    if (childHasOwnProcess) {
        ASSERT_EQ(after.frames.size(), before.frames.size());
        for (size_t i = 0; i < after.frames.size(); ++i) {
            SCOPED_TRACE(i);
            EXPECT_WK_STREQ(before.frames[i].selectedText, after.frames[i].selectedText);
            EXPECT_TRUE(CGPointEqualToPoint(before.frames[i].scrollPosition, after.frames[i].scrollPosition));
            EXPECT_EQ(before.frames[i].hasFocus, after.frames[i].hasFocus);
        }
#if PLATFORM(IOS_FAMILY)
        EXPECT_TRUE(CGPointEqualToPoint(before.contentOffset, after.contentOffset));
#endif
    } else {
        // Without site isolation, the find selects the next match before the find UI is hidden.
        EXPECT_EQ(after.framesWithSelection(), Vector<Vector<unsigned>> { { 0 } });
    }
    EXPECT_TRUE(CGRectIsNull(after.textIndicatorRect));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
#if PLATFORM(MAC)
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(showsNoYellowPixels(webView, mainMatchRect));
    EXPECT_TRUE(showsNoYellowPixels(webView, textRectInView(webView, { 0 }, @"hello")));
#endif
    EXPECT_EQ(callbacks.size(), 2u);
}

TEST_P(FindAcrossFrames, SupersededFindDoesNotMarkOldQueryAgain)
{
    FindTestPage page { { .body = "<p>hello</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>help</p>"_s } } }, GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

#if PLATFORM(IOS_FAMILY)
    [webView focusInWindow];
#endif
    [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').focus()"];
    ASSERT_TRUE(Util::waitFor([&] {
        return [frameInfo(webView, { 0 }) _isFocused];
    }));

    pid_t childProcessIdentifier { processIdentifier(webView, { 0 }) };
    bool childHasOwnProcess { childProcessIdentifier != processIdentifier(webView, { }) };
    {
        std::optional<StoppedProcess> stoppedChild;
        if (childHasOwnProcess)
            stoppedChild.emplace(childProcessIdentifier);
        [webView _findString:@"hel" options:safariFindOptions maxCount:1000];
        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    }
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));

    auto& callbacks { [findDelegate callbacks] };
    EXPECT_WK_STREQ("hel", callbacks[0].string);
    EXPECT_TRUE(callbacks[0].found);
    EXPECT_EQ(callbacks[0].matchCount, 2u);
    EXPECT_WK_STREQ("hello", callbacks[1].string);
    EXPECT_TRUE(callbacks[1].found);
    EXPECT_EQ(callbacks[1].matchCount, 1u);
    EXPECT_EQ(callbacks[1].matchIndex, 0);

    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
    auto snapshot { FindStateSnapshot::capture(webView) };
    EXPECT_EQ(snapshot.framesWithSelection(), Vector<Vector<unsigned>> { { } });
    auto mainFrame { snapshot.frame({ }) };
    ASSERT_TRUE(mainFrame);
    EXPECT_WK_STREQ("hello", mainFrame->selectedText);
    EXPECT_EQ(callbacks.size(), 2u);
}

TEST_P(FindAcrossFrames, FindAfterHideFindUIDuringFindNextStartsAtItsMatch)
{
    FindTestPage page { { .body = "<p>hello</p><p>hello</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s } } }, GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];
    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    RetainPtr mainFrame { frameInfo(webView, { }) };
    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    EXPECT_EQ(selectedParagraphIndex(webView, mainFrame.get()), 0);

    {
        StoppedProcess stoppedMainFrame { [mainFrame _processIdentifier] };
        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
        [webView _hideFindUI];
    }
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    [webView objectByEvaluatingJavaScript:@"0" inFrame:childFrame.get()];

    auto& callbacks { [findDelegate callbacks] };
    EXPECT_TRUE(callbacks[1].found);
    EXPECT_TRUE(CGRectIsNull(FindStateSnapshot::capture(webView).textIndicatorRect));
    EXPECT_EQ(textMatchMarkerCountInFrame(webView, mainFrame.get()), 0u);
    EXPECT_EQ(textMatchMarkerCountInFrame(webView, childFrame.get()), 0u);

    // With site isolation, the Find Next ended by _hideFindUI selected nothing, so the next find selects the main frame's second match.
    bool childHasOwnProcess { [childFrame _processIdentifier] != [mainFrame _processIdentifier] };
    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 3));

    EXPECT_TRUE(callbacks[2].found);
    EXPECT_EQ(callbacks[2].matchCount, 3u);
    auto snapshot { FindStateSnapshot::capture(webView) };
    if (childHasOwnProcess) {
        EXPECT_EQ(callbacks[2].matchIndex, 1);
        EXPECT_EQ(snapshot.framesWithSelection(), Vector<Vector<unsigned>> { { } });
        EXPECT_EQ(selectedParagraphIndex(webView, mainFrame.get()), 1);
    } else {
        EXPECT_EQ(snapshot.framesWithSelection(), Vector<Vector<unsigned>> { { 0 } });
        EXPECT_WK_STREQ("hello", snapshot.frame({ 0 })->selectedText);
    }
#if PLATFORM(MAC)
    EXPECT_TRUE(Util::waitFor([&] {
        return !CGRectIsNull(FindStateSnapshot::capture(webView).textIndicatorRect);
    }));
#endif
    EXPECT_EQ(callbacks.size(), 3u);
}

TEST_P(FindAcrossFrames, FailedFindInTargetFrameClearsHighlightsInEveryFrame)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    pid_t childProcessIdentifier { processIdentifier(webView, { 0 }) };
    bool childHasOwnProcess { childProcessIdentifier != processIdentifier(webView, { }) };
    {
        std::optional<StoppedProcess> stoppedChild;
        if (childHasOwnProcess)
            stoppedChild.emplace(childProcessIdentifier);
        [webView _findString:@"hello" options:highlightFindOptions maxCount:1000];
        [webView objectByEvaluatingJavaScript:@"document.querySelector('p').remove()"];
    }
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));

    // Without site isolation, the find selects the match before the removal.
    auto& callbacks { [findDelegate callbacks] };
    EXPECT_WK_STREQ("hello", callbacks[0].string);
    EXPECT_EQ(callbacks[0].found, !childHasOwnProcess);
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), childHasOwnProcess ? 0u : 1u);
    EXPECT_EQ(callbacks.size(), 1u);
}

TEST_P(FindAcrossFrames, FailedFindKeepsHighlightsOfNewerCount)
{
    FindTestPage page { { .body = "<p>hello</p><p>world</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s } } }, GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

#if PLATFORM(IOS_FAMILY)
    [webView focusInWindow];
#endif
    [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').focus()"];
    ASSERT_TRUE(Util::waitFor([&] {
        return [frameInfo(webView, { 0 }) _isFocused];
    }));

    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    pid_t mainFrameProcessIdentifier { processIdentifier(webView, { }) };
    bool childHasOwnProcess { [childFrame _processIdentifier] != mainFrameProcessIdentifier };
    {
        std::optional<StoppedProcess> stoppedMainFrame;
        if (childHasOwnProcess)
            stoppedMainFrame.emplace(mainFrameProcessIdentifier);
        [webView _findString:@"hello" options:highlightFindOptions maxCount:1000];
        [webView objectByEvaluatingJavaScript:@"document.querySelector('p').remove()" inFrame:childFrame.get()];
        [webView _countStringMatches:@"world" options:_WKFindOptionsShowHighlight maxCount:1000];
    }
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));

    // Without site isolation, the find selects the match before the removal.
    auto& callbacks { [findDelegate callbacks] };
    EXPECT_WK_STREQ("hello", callbacks[0].string);
    EXPECT_EQ(callbacks[0].found, !childHasOwnProcess);
    EXPECT_TRUE(Util::waitFor([&] {
        return textMatchMarkerCount(webView, { }) == 1;
    }));
    EXPECT_EQ(callbacks.size(), 1u);
}

TEST_P(FindAcrossFrames, SubframeProvisionalLoadClearsHighlightsInEveryFrame)
{
    enum class Load : bool { Navigation, AppendedFrame };
    for (auto load : { Load::Navigation, Load::AppendedFrame }) {
        SCOPED_TRACE(static_cast<int>(load));
        FrameSpec root {
            .body = "<p>hello</p>"_s,
            .children = {
                { .host = "b.com"_s, .body = "<p>hello</p>"_s },
                { .host = "c.com"_s, .body = "<p>hello</p>"_s },
            },
        };
        HTTPServer::ResponseMap resources;
        resources.add("/next"_s, HTTPResponse { "<p>next</p>"_s });
        RetainPtr configuration { configurationWithInternals() };
        setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
        FindTestPage page { root, GetParam(), configuration, WTF::move(resources) };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];
        bool childFramesHaveOwnProcesses { processIdentifier(webView, { 0 }) != processIdentifier(webView, { }) };
        if (childFramesHaveOwnProcesses)
            EXPECT_NE(processIdentifier(webView, { 0 }), processIdentifier(webView, { 1 }));

        [webView _findString:@"hello" options:highlightFindOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
        EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);
        EXPECT_EQ(textMatchMarkerCount(webView, { 1 }), 1u);

        RetainPtr navigationDelegate { navigationDelegateAllowingAnyCertificate(webView) };
        if (load == Load::Navigation)
            [webView evaluateJavaScript:@"location.href = '/next'" inFrame:frameInfo(webView, { 1 }).get() completionHandler:nil];
        else
            [webView evaluateJavaScript:@"document.body.appendChild(Object.assign(document.createElement('iframe'), { src: 'https://d.com/next' }))" completionHandler:nil];
        [navigationDelegate waitForDidFinishLoadInSubframe];
        if (load == Load::AppendedFrame && childFramesHaveOwnProcesses)
            EXPECT_NE(processIdentifier(webView, { 2 }), processIdentifier(webView, { 0 }));

        EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
        EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
    }
}

TEST_P(FindAcrossFrames, SubframeProvisionalLoadDuringFindNextSelectsNextMatch)
{
    FindTestPage page { { .body = "<p>hello</p><p>hello</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s } } }, GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];
    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    RetainPtr mainFrame { frameInfo(webView, { }) };
    EXPECT_EQ(selectedParagraphIndex(webView, mainFrame.get()), 0);

    pid_t childProcessIdentifier { processIdentifier(webView, { 0 }) };
    {
        std::optional<StoppedProcess> stoppedChild;
        if (childProcessIdentifier != [mainFrame _processIdentifier])
            stoppedChild.emplace(childProcessIdentifier);
        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
        [webView objectByEvaluatingJavaScript:@"document.body.appendChild(document.createElement('iframe')); 0" inFrame:mainFrame.get()];
    }
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));

    EXPECT_TRUE([findDelegate callbacks][1].found);
    EXPECT_EQ([findDelegate callbacks][1].matchIndex, 1);
    EXPECT_TRUE(Util::waitFor([&] {
        return selectedParagraphIndex(webView, mainFrame.get()) == 1;
    }));
    auto snapshot { FindStateSnapshot::capture(webView) };
    EXPECT_EQ(snapshot.framesWithSelection(), Vector<Vector<unsigned>> { { } });
    EXPECT_TRUE(CGRectIsNull(snapshot.textIndicatorRect));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
    EXPECT_EQ([findDelegate callbacks].size(), 2u);
}

TEST_P(FindAcrossFrames, SubframeProvisionalLoadBeforeProcessHandlesFindNextKeepsHighlights)
{
    FindTestPage page { { .body = "<p>hello</p><p>hello</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s } } }, GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];
    static constexpr auto options { static_cast<_WKFindOptions>(safariFindOptions | _WKFindOptionsShowHighlight) };
    [webView _findString:@"hello" options:options maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);

    [webView evaluateJavaScript:@"document.body.appendChild(document.createElement('iframe'))" completionHandler:nil];
    [webView _findString:@"hello" options:options maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));

    EXPECT_TRUE([findDelegate callbacks][1].found);
    EXPECT_EQ(selectedParagraphIndex(webView, frameInfo(webView, { }).get()), 1);
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);
#if PLATFORM(MAC)
    EXPECT_TRUE(Util::waitFor([&] {
        return !CGRectIsNull(FindStateSnapshot::capture(webView).textIndicatorRect);
    }));
#endif
    EXPECT_EQ([findDelegate callbacks].size(), 2u);
}

TEST_P(FindAcrossFrames, FailedMainFrameLoadClearsHighlightsInEveryFrame)
{
    HTTPServer::ResponseMap resources;
    resources.add("/next"_s, HTTPResponse { "<p>next</p>"_s });
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithInternals(), WTF::move(resources) };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"hello" options:highlightFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);
    bool childHasOwnProcess { processIdentifier(webView, { 0 }) != processIdentifier(webView, { }) };
#if PLATFORM(MAC)
    CGRect mainMatchRect { textRectInView(webView, { }, @"hello") };
    CGRect childMatchRect { textRectInView(webView, { 0 }, @"hello") };
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(showsYellowPixels(webView, mainMatchRect));
    EXPECT_TRUE(showsYellowPixels(webView, childMatchRect));
#endif

    HeldNavigationResponse navigation { webView, @"/next" };

    // Until the load ends, the main frame's frozen layer tree still shows its highlights, and the child frame's highlights stay too.
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), childHasOwnProcess ? 1u : 0u);
#if PLATFORM(MAC)
    EXPECT_TRUE(showsYellowPixels(webView, mainMatchRect));
    EXPECT_TRUE(showsYellowPixels(webView, childMatchRect));
#endif

    navigation.cancel();

    EXPECT_EQ([webView mainFrame].childFrames.count, 1u);
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
#if PLATFORM(MAC)
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(showsNoYellowPixels(webView, mainMatchRect));
    EXPECT_TRUE(showsNoYellowPixels(webView, childMatchRect));
#endif
}

TEST_P(FindAcrossFrames, FailedCrossSiteMainFrameLoadKeepsHighlightsInEveryFrame)
{
    HTTPServer::ResponseMap resources;
    resources.add("/next"_s, HTTPResponse { "<p>next</p>"_s });
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithInternals(), WTF::move(resources) };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"hello" options:highlightFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);

    HeldNavigationResponse navigation { webView, @"https://c.com/next" };

    EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);

    navigation.cancel();

    EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);
}

TEST_P(FindAcrossFrames, FindDuringMainFrameLoadKeepsHighlightsWhenLoadFails)
{
    HTTPServer::ResponseMap resources;
    resources.add("/next"_s, HTTPResponse { "<p>next</p>"_s });
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithInternals(), WTF::move(resources) };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"hello" options:highlightFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));

    HeldNavigationResponse navigation { webView, @"/next" };

    [webView _findString:@"hello" options:highlightFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);

    navigation.cancel();
    [webView objectByEvaluatingJavaScript:@"0" inFrame:frameInfo(webView, { 0 }).get()];

    EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);
}

TEST_P(FindAcrossFrames, FailedMainFrameLoadToChildFrameSiteWithOpenedWindowClearsHighlightsInEveryFrame)
{
    HTTPServer::ResponseMap resources;
    resources.add("/opened"_s, HTTPResponse { "<p>opened</p>"_s });
    resources.add("/next"_s, HTTPResponse { "<p>next</p>"_s });
    RetainPtr configuration { configurationWithInternals() };
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    [configuration preferences].javaScriptCanOpenWindowsAutomatically = YES;
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configuration, WTF::move(resources) };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    RetainPtr openedNavigationDelegate { adoptNS([TestNavigationDelegate new]) };
    [openedNavigationDelegate allowAnyTLSCertificate];
    bool openedWindowDidFinishLoading { false };
    [openedNavigationDelegate setDidFinishNavigation:makeBlockPtr([&](WKWebView *, WKNavigation *) {
        openedWindowDidFinishLoading = true;
    }).get()];
    RetainPtr<TestWKWebView> openedWebView;
    RetainPtr uiDelegate { adoptNS([TestUIDelegate new]) };
    [uiDelegate setCreateWebViewWithConfiguration:makeBlockPtr([&](WKWebViewConfiguration *openedConfiguration, WKNavigationAction *, WKWindowFeatures *) -> WKWebView * {
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:openedConfiguration]);
        [openedWebView setNavigationDelegate:openedNavigationDelegate.get()];
        return openedWebView.get();
    }).get()];
    [webView setUIDelegate:uiDelegate.get()];
    [webView evaluateJavaScript:@"window.open('https://c.com/opened')" completionHandler:nil];
    Util::run(&openedWindowDidFinishLoading);

    [webView _findString:@"hello" options:highlightFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);
    pid_t childProcessIdentifier { processIdentifier(webView, { 0 }) };
    bool childHasOwnProcess { childProcessIdentifier != processIdentifier(webView, { }) };
#if PLATFORM(MAC)
    CGRect mainMatchRect { textRectInView(webView, { }, @"hello") };
    CGRect childMatchRect { textRectInView(webView, { 0 }, @"hello") };
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(showsYellowPixels(webView, mainMatchRect));
    EXPECT_TRUE(showsYellowPixels(webView, childMatchRect));
#endif

    HeldNavigationResponse navigation { webView, @"https://b.com/next" };
    EXPECT_EQ([webView _provisionalWebProcessIdentifier], childHasOwnProcess ? childProcessIdentifier : 0);

    EXPECT_EQ(textMatchMarkerCount(webView, { }), childHasOwnProcess ? 1u : 0u);
#if PLATFORM(MAC)
    EXPECT_TRUE(showsYellowPixels(webView, mainMatchRect));
    EXPECT_TRUE(showsYellowPixels(webView, childMatchRect));
#endif

    navigation.cancel();

    EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
}

#if PLATFORM(MAC)

TEST_P(FindAcrossFrames, ClickDuringFindKeepsFocusInClickedField)
{
    enum class ClickTiming : bool { BeforeChildFrameReplies, AfterChildFrameReplies };
    for (auto timing : { ClickTiming::BeforeChildFrameReplies, ClickTiming::AfterChildFrameReplies }) {
        SCOPED_TRACE(static_cast<int>(timing));
        FindTestPage page { { .body = "<input id='field'><p>world</p><p>hello</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>hello</p>"_s } } }, GetParam(), configurationWithInternals() };
        TestWKWebView *webView { page.webView() };
        PublicFindAPITester find { webView };
        EXPECT_TRUE(find.findString(@"world"));
        CGRect worldMatchRect { textRectInView(webView, { }, @"world") };
        [webView waitForNextPresentationUpdate];
        EXPECT_TRUE(showsYellowPixels(webView, worldMatchRect));

        RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];

        CGPoint fieldMidpoint { [webView elementMidpointFromSelector:@"#field"] };
        RetainPtr mainFrame { frameInfo(webView, { }) };
        RetainPtr childFrame { frameInfo(webView, { 0 }) };
        pid_t mainFrameProcessIdentifier { [mainFrame _processIdentifier] };
        pid_t childProcessIdentifier { [childFrame _processIdentifier] };
        if (childProcessIdentifier == mainFrameProcessIdentifier) {
            [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
            clickAtPoint(webView, fieldMidpoint);
        } else if (timing == ClickTiming::BeforeChildFrameReplies) {
            StoppedProcess stoppedChild { childProcessIdentifier };
            [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
            clickAtPoint(webView, fieldMidpoint);
        } else {
            // The main frame's process handles the click after the UI process has sent SelectLastFoundRange.
            std::optional<StoppedProcess> stoppedChild { std::in_place, childProcessIdentifier };
            [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
            ASSERT_TRUE(Util::waitFor([&] {
                return textMatchMarkerCountInFrame(webView, mainFrame.get()) == 1;
            }));

            StoppedProcess stoppedMainFrame { mainFrameProcessIdentifier };
            [webView sendClickAtPoint:[webView convertPoint:fieldMidpoint toView:nil]];
            stoppedChild = std::nullopt;
            [webView objectByEvaluatingJavaScript:@"0" inFrame:childFrame.get()];
        }
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        [webView waitForPendingMouseEvents];

        auto& callbacks { [findDelegate callbacks] };
        EXPECT_WK_STREQ("hello", callbacks[0].string);
        EXPECT_TRUE(callbacks[0].found);
        EXPECT_EQ(callbacks[0].matchCount, 2u);
        EXPECT_EQ(callbacks[0].matchIndex, 0);

        EXPECT_WK_STREQ("field", [webView stringByEvaluatingJavaScript:@"document.activeElement.id"]);
        auto after { FindStateSnapshot::capture(webView) };
        EXPECT_TRUE(after.framesWithSelection().isEmpty());
        EXPECT_TRUE(CGRectIsNull(after.textIndicatorRect));
        EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
        EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
        [webView waitForNextPresentationUpdate];
        EXPECT_TRUE(showsNoYellowPixels(webView, worldMatchRect));
        EXPECT_TRUE(showsNoYellowPixels(webView, textRectInView(webView, { }, @"hello")));
        EXPECT_TRUE(showsNoYellowPixels(webView, textRectInView(webView, { 0 }, @"hello")));
        EXPECT_EQ(callbacks.size(), 1u);
    }
}

TEST_P(FindAcrossFrames, MouseDownOnFindOverlayClearsHighlightsInEveryFrame)
{
    struct Press {
        ASCIILiteral description;
        _WKFindOptions findOptions;
        bool inChildFrame { false };
        unsigned markerCountAfterPress { 0 };
    };
    Vector<Press> presses {
        { "main frame"_s, static_cast<_WKFindOptions>(safariFindOptions | _WKFindOptionsShowHighlight) },
        { "child frame"_s, static_cast<_WKFindOptions>(safariFindOptions | _WKFindOptionsShowHighlight), true },
        { "after a find without the overlay"_s, highlightFindOptions, false, 1 },
    };
    for (auto& press : presses) {
        SCOPED_TRACE(press.description.characters());
        FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithInternals() };
        TestWKWebView *webView { page.webView() };
        RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
        [webView _setFindDelegate:findDelegate.get()];

        [webView _findString:@"hello" options:press.findOptions maxCount:1000];
        ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
        EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
        EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);

        clickAtPoint(webView, press.inChildFrame ? [webView elementMidpointFromSelector:@"iframe"] : CGPointMake(700, 500));

        EXPECT_EQ(textMatchMarkerCount(webView, { }), press.markerCountAfterPress);
        EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), press.markerCountAfterPress);
    }
}

TEST_P(FindAcrossFrames, FindAfterMouseDownWhileMainFrameIsBusyKeepsMarkersInEveryFrame)
{
    FrameSpec root {
        .body = "<p>hello</p><p>hello</p>"_s,
        .children = { { .host = "b.com"_s, .body = "<p>hello</p><p>hello</p>"_s, .iframeAttributes = "style='position: absolute; left: 100px; top: 150px; width: 400px; height: 200px'"_s } },
    };
    FindTestPage page { root, GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);

    clickWhileMainFrameIsStopped(webView, CGPointMake(700, 500), [&] {
        [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    });
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 2));
    [webView waitForPendingMouseEvents];

    // The press put the caret after the main frame's matches, so the find selects the child frame's first match.
    auto& callbacks { [findDelegate callbacks] };
    EXPECT_TRUE(callbacks[1].found);
    EXPECT_EQ(callbacks[1].matchCount, 4u);
    EXPECT_EQ(FindStateSnapshot::capture(webView).framesWithSelection(), Vector<Vector<unsigned>> { { 0 } });
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);
}

TEST_P(FindAcrossFrames, CountAfterMouseDownWhileMainFrameIsBusyClearsFindIndicator)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    // With the child frame focused, only the child frame's process shows the find indicator and the active match.
    [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').focus()"];
    ASSERT_TRUE(Util::waitFor([&] {
        return [frameInfo(webView, { 0 }) _isFocused];
    }));
    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ(FindStateSnapshot::capture(webView).framesWithSelection(), Vector<Vector<unsigned>> { { 0 } });
    ASSERT_TRUE(Util::waitFor([&] {
        return !CGRectIsNull(FindStateSnapshot::capture(webView).textIndicatorRect);
    }));
    CGRect childMatchRect { textRectInView(webView, { 0 }, @"hello") };
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(showsYellowPixels(webView, childMatchRect));

    clickWhileMainFrameIsStopped(webView, CGPointMake(700, 500), [&] {
        [webView _countStringMatches:@"hello" options:_WKFindOptionsCaseInsensitive maxCount:1000];
    });
    [webView waitForPendingMouseEvents];
    [webView objectByEvaluatingJavaScript:@"0" inFrame:frameInfo(webView, { 0 }).get()];

    EXPECT_TRUE(CGRectIsNull(FindStateSnapshot::capture(webView).textIndicatorRect));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(showsNoYellowPixels(webView, childMatchRect));
}

TEST_P(FindAcrossFrames, HideFindUIDuringFindStringMatchesClearsHighlightsInEveryFrame)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    CGRect mainMatchRect { textRectInView(webView, { }, @"hello") };
    CGRect childMatchRect { textRectInView(webView, { 0 }, @"hello") };

    RetainPtr childFrame { frameInfo(webView, { 0 }) };
    pid_t childProcessIdentifier { [childFrame _processIdentifier] };
    bool childHasOwnProcess { childProcessIdentifier != processIdentifier(webView, { }) };
    {
        std::optional<StoppedProcess> stoppedChild;
        if (childHasOwnProcess)
            stoppedChild.emplace(childProcessIdentifier);
        findStringMatches(webView, @"hello", kWKFindOptionsCaseInsensitive | kWKFindOptionsShowOverlay | kWKFindOptionsShowHighlight);
        [webView _hideFindUI];
    }
    [webView objectByEvaluatingJavaScript:@"0" inFrame:childFrame.get()];

    EXPECT_EQ(textMatchMarkerCount(webView, { }), 0u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 0u);
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(showsNoYellowPixels(webView, mainMatchRect));
    EXPECT_TRUE(showsNoYellowPixels(webView, childMatchRect));
}

TEST_P(FindAcrossFrames, FindStringMatchesEndsFindStringInFlight)
{
    FindTestPage page { { .body = "<p>hello</p>"_s, .children = { { .host = "b.com"_s, .body = "<p>help hello</p>"_s } } }, GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').focus()"];
    ASSERT_TRUE(Util::waitFor([&] {
        return [frameInfo(webView, { 0 }) _isFocused];
    }));

    pid_t childProcessIdentifier { processIdentifier(webView, { 0 }) };
    bool childHasOwnProcess { childProcessIdentifier != processIdentifier(webView, { }) };
    {
        std::optional<StoppedProcess> stoppedChild;
        if (childHasOwnProcess)
            stoppedChild.emplace(childProcessIdentifier);
        [webView _findString:@"hel" options:safariFindOptions maxCount:1000];
        findStringMatches(webView, @"hello");
    }
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));

    auto& callbacks { [findDelegate callbacks] };
    EXPECT_WK_STREQ("hel", callbacks[0].string);
    EXPECT_TRUE(callbacks[0].found);
    EXPECT_EQ(callbacks[0].matchCount, 3u);

    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
    auto childFrame { FindStateSnapshot::capture(webView).frame({ 0 }) };
    ASSERT_TRUE(childFrame);
    // With site isolation, the "hel" find ends before selecting a match.
    EXPECT_WK_STREQ(childHasOwnProcess ? "" : "hel", childFrame->selectedText);
    EXPECT_EQ(callbacks.size(), 1u);
}

TEST_P(FindAcrossFrames, FindStringMatchesAfterMouseDownWhileMainFrameIsBusyKeepsMarkersInEveryFrame)
{
    FindTestPage page { FindTestFixtures::crossOriginChild(), GetParam(), configurationWithInternals() };
    TestWKWebView *webView { page.webView() };
    RetainPtr findDelegate { adoptNS([FindAcrossFramesFindDelegate new]) };
    [webView _setFindDelegate:findDelegate.get()];

    [webView _findString:@"hello" options:safariFindOptions maxCount:1000];
    ASSERT_TRUE(waitForFindCallbacks(findDelegate.get(), 1));
    EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);

    clickWhileMainFrameIsStopped(webView, CGPointMake(700, 500), [&] {
        findStringMatches(webView, @"hello");
    });
    [webView waitForPendingMouseEvents];
    [webView objectByEvaluatingJavaScript:@"0" inFrame:frameInfo(webView, { 0 }).get()];

    EXPECT_EQ(textMatchMarkerCount(webView, { }), 1u);
    EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 1u);
}

void FindAcrossFrames::checkFindStringMatchesFollowedBy(SiteIsolation siteIsolation, RequestAfterFindStringMatches laterRequest)
{
    static constexpr auto body { "<p>hello</p><p>world world</p>"_s };
    FindTestPage page { { .body = body, .children = { { .host = "b.com"_s, .body = body } } }, siteIsolation, configurationWithInternals() };
    TestWKWebView *webView { page.webView() };

    pid_t childProcessIdentifier { processIdentifier(webView, { 0 }) };
    {
        std::optional<StoppedProcess> stoppedChild;
        if (childProcessIdentifier != processIdentifier(webView, { }))
            stoppedChild.emplace(childProcessIdentifier);
        findStringMatches(webView, @"hello", kWKFindOptionsCaseInsensitive | kWKFindOptionsShowOverlay | kWKFindOptionsShowHighlight);
        switch (laterRequest) {
        case RequestAfterFindStringMatches::CountWithHighlight:
            [webView _countStringMatches:@"world" options:_WKFindOptionsShowHighlight maxCount:1000];
            break;
        case RequestAfterFindStringMatches::FindStringMatchesWithoutFindUI:
            findStringMatches(webView, @"world", kWKFindOptionsCaseInsensitive);
            break;
        }
    }
    [webView objectByEvaluatingJavaScript:@"0" inFrame:frameInfo(webView, { 0 }).get()];

    switch (laterRequest) {
    case RequestAfterFindStringMatches::CountWithHighlight:
        EXPECT_EQ(textMatchMarkerCount(webView, { }), 2u);
        EXPECT_EQ(textMatchMarkerCount(webView, { 0 }), 2u);
        break;
    case RequestAfterFindStringMatches::FindStringMatchesWithoutFindUI:
        [webView waitForNextPresentationUpdate];
        EXPECT_TRUE(showsYellowPixels(webView, textRectInView(webView, { }, @"hello")));
        EXPECT_TRUE(showsYellowPixels(webView, textRectInView(webView, { 0 }, @"hello")));
        break;
    }
}

TEST_P(FindAcrossFrames, FindStringMatchesKeepsHighlightsOfNewerCount)
{
    checkFindStringMatchesFollowedBy(GetParam(), RequestAfterFindStringMatches::CountWithHighlight);
}

TEST_P(FindAcrossFrames, FindStringMatchesWithoutFindUIKeepsHighlightsOfEarlierOne)
{
    checkFindStringMatchesFollowedBy(GetParam(), RequestAfterFindStringMatches::FindStringMatchesWithoutFindUI);
}

#endif // PLATFORM(MAC)

} // namespace TestWebKitAPI
