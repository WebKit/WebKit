/*
 * Copyright (C) 2015 Apple Inc. All rights reserved.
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

#import "Helpers/cocoa/FindInPageUtilities.h"
#import "Helpers/cocoa/FindStateSnapshot.h"
#import "InstanceMethodSwizzler.h"
#import "Helpers/cocoa/PDFTestHelpers.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/TextFinderTester.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKFindDelegate.h>
#import <wtf/BlockPtr.h>
#import <wtf/RetainPtr.h>

#if PLATFORM(IOS_FAMILY)
#import "TestInputDelegate.h"
#import "UIKitSPIForTesting.h"
#endif

#if ENABLE(VIDEO) && (!PLATFORM(IOS_FAMILY) || HAVE(UIFINDINTERACTION))

static RetainPtr<WKWebViewConfiguration> configurationWithFindInVideoEnabled()
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"FindInVideoEnabled"]) {
            [[configuration preferences] _setEnabled:YES forFeature:feature];
            break;
        }
    }
    return configuration;
}

static double waitForVideoCurrentTimeNear(TestWKWebView *webView, double expectedTime)
{
    double currentTime = 0;
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        currentTime = [[webView objectByEvaluatingJavaScript:@"document.querySelector('video').currentTime"] doubleValue];
        if (currentTime > expectedTime - 0.1 && currentTime < expectedTime + 0.1)
            break;
        [webView waitForNextPresentationUpdate];
    }
    return currentTime;
}

#endif // ENABLE(VIDEO) && (!PLATFORM(IOS_FAMILY) || HAVE(UIFINDINTERACTION))

#if !PLATFORM(IOS_FAMILY)

constexpr auto noFindOptions = (NSTextFinderAsynchronousDocumentFindOptions)0;
constexpr auto backwardsFindOptions = NSTextFinderAsynchronousDocumentFindOptionsBackwards;
constexpr auto wrapFindOptions = NSTextFinderAsynchronousDocumentFindOptionsWrap;
constexpr auto wrapBackwardsFindOptions = (NSTextFinderAsynchronousDocumentFindOptions)(NSTextFinderAsynchronousDocumentFindOptionsWrap | NSTextFinderAsynchronousDocumentFindOptionsBackwards);

typedef id <NSTextFinderAsynchronousDocumentFindMatch> FindMatch;

struct FindResult {
    RetainPtr<NSArray> matches;
    BOOL didWrap { NO };
};

static FindResult findMatches(WKWebView *webView, NSString *findString, NSTextFinderAsynchronousDocumentFindOptions findOptions = noFindOptions, NSUInteger maxResults = NSUIntegerMax)
{
    __block FindResult result;
    __block bool done = false;

    [webView findMatchesForString:findString relativeToMatch:nil findOptions:findOptions maxResults:maxResults resultCollector:^(NSArray *matches, BOOL didWrap) {
        result.matches = matches;
        result.didWrap = didWrap;
        done = true;
    }];

    TestWebKitAPI::Util::run(&done);

    return result;
}

static NSUInteger replaceMatches(WKWebView *webView, NSArray<FindMatch> *matchesToReplace, NSString *replacementText)
{
    __block NSUInteger result;
    __block bool done = false;

    [webView replaceMatches:matchesToReplace withString:replacementText inSelectionOnly:NO resultCollector:^(NSUInteger replacementCount) {
        result = replacementCount;
        done = true;
    }];

    TestWebKitAPI::Util::run(&done);
    return result;
}

TEST(WebKit, FindInPage)
{
    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 200, 200)]);
    [webView _setOverrideDeviceScaleFactor:2];

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    // Find all matches.
    auto result = findMatches(webView.get(), @"Birthday");
    EXPECT_EQ((NSUInteger)360, [result.matches count]);
    RetainPtr<FindMatch> match = [result.matches objectAtIndex:0];
    EXPECT_EQ((NSUInteger)1, [match textRects].count);

    // Ensure that the generated image has the correct DPI.
    __block bool generateTextImageDone = false;
    [match generateTextImage:^(NSImage *image) {
        CGImageRef CGImage = [image CGImageForProposedRect:nil context:nil hints:nil];
        EXPECT_EQ(image.size.width, CGImageGetWidth(CGImage) / 2);
        EXPECT_EQ(image.size.height, CGImageGetHeight(CGImage) / 2);
        generateTextImageDone = true;
    }];
    TestWebKitAPI::Util::run(&generateTextImageDone);

    // Find one match, doing an incremental search.
    result = findMatches(webView.get(), @"Birthday", noFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    RetainPtr<FindMatch> firstMatch = [result.matches firstObject];
    EXPECT_EQ((NSUInteger)1, [firstMatch textRects].count);

    // Find the next match in incremental mode.
    result = findMatches(webView.get(), @"Birthday", noFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    RetainPtr<FindMatch> secondMatch = [result.matches firstObject];
    EXPECT_EQ((NSUInteger)1, [secondMatch textRects].count);
    EXPECT_FALSE(NSEqualRects([[firstMatch textRects].lastObject rectValue], [[secondMatch textRects].lastObject rectValue]));

    // Find the previous match in incremental mode.
    result = findMatches(webView.get(), @"Birthday", backwardsFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    RetainPtr<FindMatch> firstMatchAgain = [result.matches firstObject];
    EXPECT_EQ((NSUInteger)1, [firstMatchAgain textRects].count);
    EXPECT_TRUE(NSEqualRects([[firstMatch textRects].lastObject rectValue], [[firstMatchAgain textRects].lastObject rectValue]));

    // Ensure that we cap the number of matches. There are actually 1600, but we only get the first 1000.
    result = findMatches(webView.get(), @" ");
    EXPECT_EQ((NSUInteger)1000, [result.matches count]);
}

TEST(WebKit, FindInPageSelectMatch)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 200, 200)]);
    auto request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]];
    [webView _setUsePlatformFindUI:NO];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    auto result = findMatches(webView.get(), @"Birthday");
    RetainPtr match = [result.matches objectAtIndex:0];

    [webView selectFindMatch:match.get() completionHandler:nil];
    while (![webView selectionRangeHasStartOffset:19 endOffset:27])
        TestWebKitAPI::Util::spinRunLoop();
}

TEST(WebKit, FindInPageWithPlatformPresentation)
{
    // This should be the same as above, but does not generate rects or images, so that AppKit won't paint its find UI.

    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 200, 200)]);
    [webView _setOverrideDeviceScaleFactor:2];
    [webView _setUsePlatformFindUI:NO];

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    // Find all matches, but recieve no rects.
    auto result = findMatches(webView.get(), @"Birthday");
    EXPECT_EQ((NSUInteger)360, [result.matches count]);
    RetainPtr<FindMatch> match = [result.matches objectAtIndex:0];
    EXPECT_EQ((NSUInteger)0, [match textRects].count);

    // Ensure that no image is generated.
    __block bool generateTextImageDone = false;
    [match generateTextImage:^(NSImage *image) {
        EXPECT_EQ(image, nullptr);
        generateTextImageDone = true;
    }];
    TestWebKitAPI::Util::run(&generateTextImageDone);

    // Ensure that we cap the number of matches. There are actually 1600, but we only get the first 1000.
    result = findMatches(webView.get(), @" ");
    EXPECT_EQ((NSUInteger)1000, [result.matches count]);
}

TEST(WebKit, FindInPageWrapping)
{
    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)]);
    [webView _setOverrideDeviceScaleFactor:2];

    [webView loadHTMLString:@"word word" baseURL:nil];
    [webView _test_waitForDidFinishNavigation];

    // Find one match, doing an incremental search.
    auto result = findMatches(webView.get(), @"word", wrapFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    EXPECT_FALSE(result.didWrap);

    result = findMatches(webView.get(), @"word", wrapFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    EXPECT_FALSE(result.didWrap);

    // The next match should wrap.
    result = findMatches(webView.get(), @"word", wrapFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    EXPECT_TRUE(result.didWrap);

    // Going backward after wrapping should wrap again.
    result = findMatches(webView.get(), @"word", wrapBackwardsFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    EXPECT_TRUE(result.didWrap);
}

TEST(WebKit, FindInPageWrappingDisabled)
{
    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)]);
    [webView _setOverrideDeviceScaleFactor:2];

    [webView loadHTMLString:@"word word" baseURL:nil];
    [webView _test_waitForDidFinishNavigation];

    // Find one match, doing an incremental search.
    auto result = findMatches(webView.get(), @"word", noFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    EXPECT_FALSE(result.didWrap);

    result = findMatches(webView.get(), @"word", noFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    EXPECT_FALSE(result.didWrap);

    // The next match should fail, because wrapping is disabled.
    result = findMatches(webView.get(), @"word", noFindOptions, 1);
    EXPECT_EQ((NSUInteger)0, [result.matches count]);
    EXPECT_FALSE(result.didWrap);
}

TEST(WebKit, FindInPageBackwardsFirst)
{
    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)]);
    [webView _setOverrideDeviceScaleFactor:2];

    [webView loadHTMLString:@"word word" baseURL:nil];
    [webView _test_waitForDidFinishNavigation];

    // Find one match, doing an incremental search.
    auto result = findMatches(webView.get(), @"word", wrapBackwardsFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);

    result = findMatches(webView.get(), @"word", wrapBackwardsFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
}

TEST(WebKit, FindInPageWrappingSubframe)
{
    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)]);
    [webView _setOverrideDeviceScaleFactor:2];

    [webView loadHTMLString:@"word <iframe srcdoc='word'>" baseURL:nil];
    [webView _test_waitForDidFinishNavigation];

    // Find one match, doing an incremental search.
    auto result = findMatches(webView.get(), @"word", wrapFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    EXPECT_FALSE(result.didWrap);

    result = findMatches(webView.get(), @"word", wrapFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    EXPECT_FALSE(result.didWrap);

    // The next match should wrap.
    result = findMatches(webView.get(), @"word", wrapFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    EXPECT_TRUE(result.didWrap);

    // Going backward after wrapping should wrap again.
    result = findMatches(webView.get(), @"word", wrapBackwardsFindOptions, 1);
    EXPECT_EQ((NSUInteger)1, [result.matches count]);
    EXPECT_TRUE(result.didWrap);
}

TEST(WebKit, FindAndReplace)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400)]);
    [webView synchronouslyLoadHTMLString:@"<body contenteditable><input id='first' value='hello'>hello world<input id='second' value='world'></body>"];

    auto result = findMatches(webView.get(), @"hello");
    EXPECT_EQ(2U, [result.matches count]);
    EXPECT_EQ(2U, replaceMatches(webView.get(), result.matches.get(), @"hi"));
    EXPECT_WK_STREQ("hi", [webView stringByEvaluatingJavaScript:@"first.value"]);
    EXPECT_WK_STREQ("world", [webView stringByEvaluatingJavaScript:@"second.value"]);
    EXPECT_WK_STREQ("hi world", [webView stringByEvaluatingJavaScript:@"document.body.textContent"]);

    result = findMatches(webView.get(), @"world");
    EXPECT_EQ(2U, [result.matches count]);
    EXPECT_EQ(1U, replaceMatches(webView.get(), @[ [result.matches firstObject] ], @"hi"));
    EXPECT_WK_STREQ("hi", [webView stringByEvaluatingJavaScript:@"first.value"]);
    EXPECT_WK_STREQ("world", [webView stringByEvaluatingJavaScript:@"second.value"]);
    EXPECT_WK_STREQ("hi hi", [webView stringByEvaluatingJavaScript:@"document.body.textContent"]);

    result = findMatches(webView.get(), @"world");
    EXPECT_EQ(1U, [result.matches count]);
    EXPECT_EQ(1U, replaceMatches(webView.get(), @[ [result.matches firstObject] ], @"hi"));
    EXPECT_WK_STREQ("hi", [webView stringByEvaluatingJavaScript:@"first.value"]);
    EXPECT_WK_STREQ("hi", [webView stringByEvaluatingJavaScript:@"second.value"]);
    EXPECT_WK_STREQ("hi hi", [webView stringByEvaluatingJavaScript:@"document.body.textContent"]);
}

TEST(WebKit, FindMatchesWithDifferentOptionsInSuccession)
{
    auto webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400)]);
    [webView synchronouslyLoadHTMLString:
        @"<p>findme</p>"
        "<p>findme</p>"
        "<p>FINDME</p>"
        "<p>findme</p>"
        "<p>foobarFINDME</p>"
    ];

    {
        auto result = findMatches(webView.get(), @"findme", noFindOptions);
        EXPECT_EQ(3U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"findme", (NSTextFinderAsynchronousDocumentFindOptions)(noFindOptions | NSTextFinderAsynchronousDocumentFindOptionsCaseInsensitive));
        EXPECT_EQ(5U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"findme", (NSTextFinderAsynchronousDocumentFindOptions)(noFindOptions | NSTextFinderAsynchronousDocumentFindOptionsStartsWith | NSTextFinderAsynchronousDocumentFindOptionsCaseInsensitive));
        EXPECT_EQ(4U, [result.matches count]);
    }
}

TEST(WebKit, FindMatchesInShadowRoots)
{
    auto webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400)]);
    [webView synchronouslyLoadHTMLString:
        @"<p>hello</p>"
        "<div id='host'></div>"
        "<p>hello</p>"
        "<script>"
        "  const host = document.getElementById('host');"
        "  const shadow = host.attachShadow({ mode: 'open' });"
        "  shadow.innerHTML = '<p>hello</p><p>shadow-only</p>';"
        "</script>"
    ];

    {
        auto result = findMatches(webView.get(), @"hello");
        EXPECT_EQ(3U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"shadow-only");
        EXPECT_EQ(1U, [result.matches count]);
    }
}

TEST(WebKit, FindMatchesCrossShadowBoundary)
{
    auto webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400)]);

    [webView synchronouslyLoadHTMLString:
        @"<span id='host'>slotted</span>"
        "<script>"
        "  const shadow = document.getElementById('host').attachShadow({ mode: 'open' });"
        "  shadow.innerHTML = 'before <slot></slot> after';"
        "</script>"
    ];

    {
        auto result = findMatches(webView.get(), @"before slotted");
        EXPECT_EQ(1U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"slotted after");
        EXPECT_EQ(1U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"before slotted after");
        EXPECT_EQ(1U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"slotted");
        EXPECT_EQ(1U, [result.matches count]);
    }
}

TEST(WebKit, FindMatchesCrossNestedShadowBoundary)
{
    auto webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400)]);

    [webView synchronouslyLoadHTMLString:
        @"<span id='outer-host'>"
        "  <span id='inner-host'>deep</span>"
        "</span>"
        "<script>"
        "  const outerShadow = document.getElementById('outer-host').attachShadow({ mode: 'open' });"
        "  outerShadow.innerHTML = 'outer-start <slot></slot> outer-end';"
        "  const innerShadow = document.getElementById('inner-host').attachShadow({ mode: 'open' });"
        "  innerShadow.innerHTML = 'inner-start <slot></slot> inner-end';"
        "</script>"
    ];

    {
        auto result = findMatches(webView.get(), @"outer-start inner-start deep");
        EXPECT_EQ(1U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"deep inner-end outer-end");
        EXPECT_EQ(1U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"outer-start inner-start deep inner-end outer-end");
        EXPECT_EQ(1U, [result.matches count]);
    }
}

TEST(WebKit, FindMatchesNotFoundAcrossNonAdjacentFlatTreeContent)
{
    auto webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400)]);

    [webView synchronouslyLoadHTMLString:
        @"before <span id='host'>middle</span> after"
        "<script>"
        "  const shadow = document.getElementById('host').attachShadow({ mode: 'open' });"
        "  shadow.innerHTML = 'shadow-start <slot></slot> shadow-end';"
        "</script>"
    ];

    {
        auto result = findMatches(webView.get(), @"before middle");
        EXPECT_EQ(0U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"middle after");
        EXPECT_EQ(0U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"before shadow-start");
        EXPECT_EQ(1U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"shadow-end after");
        EXPECT_EQ(1U, [result.matches count]);
    }
}

TEST(WebKit, FindMatchesUnslottedContentNotFound)
{
    auto webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400)]);

    [webView synchronouslyLoadHTMLString:
        @"<span id='host'>unslotted-text</span>"
        "<script>"
        "  const shadow = document.getElementById('host').attachShadow({ mode: 'open' });"
        "  shadow.innerHTML = 'shadow-only';"
        "</script>"
    ];

    {
        auto result = findMatches(webView.get(), @"unslotted-text");
        EXPECT_EQ(0U, [result.matches count]);
    }

    {
        auto result = findMatches(webView.get(), @"shadow-only");
        EXPECT_EQ(1U, [result.matches count]);
    }
}

TEST(WebKit, FindMatchesAfterDOMMutation)
{
    auto webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400)]);
    [webView synchronouslyLoadHTMLString:@"<p>findme</p><p>findme</p>"];

    {
        auto result = findMatches(webView.get(), @"findme");
        EXPECT_EQ(2U, [result.matches count]);
    }

    [webView stringByEvaluatingJavaScript:@"document.body.appendChild(document.createElement('p')).textContent = 'findme'"];

    {
        auto result = findMatches(webView.get(), @"findme");
        EXPECT_EQ(3U, [result.matches count]);
    }
}

#if ENABLE(IMAGE_ANALYSIS)

TEST(WebKit, FindTextInImageOverlay)
{
    auto configuration = retainPtr([WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400) configuration:configuration.get()]);
    [webView synchronouslyLoadTestPageNamed:@"simple-image-overlay"];
    {
        auto [matches, didWrap] = findMatches(webView.get(), @"foobar");
        EXPECT_EQ(1U, [matches count]);
        EXPECT_FALSE(didWrap);
    }

    [webView evaluateJavaScript:@"document.body.appendChild(document.createTextNode('foobar'))" completionHandler:nil];

    {
        auto [matches, didWrap] = findMatches(webView.get(), @"foobar");
        EXPECT_EQ(2U, [matches count]);
        EXPECT_FALSE(didWrap);
    }
}

#endif // ENABLE(IMAGE_ANALYSIS)

#if ENABLE(VIDEO)

TEST(WebKit, FindInPageVideoCaptionStepThroughCues)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 320, 500) configuration:configurationWithFindInVideoEnabled()]);
    [webView loadTestPageNamed:@"video-with-caption-cues"];
    [webView _test_waitForDidFinishNavigation];

    // Drop the caret at the top so find-next steps through the merged list in document order.
    [webView objectByEvaluatingJavaScript:
        @"document.querySelector('video').currentTime = 0;"
        "document.getSelection().setBaseAndExtent(document.body, 0, document.body, 0)"];

    // The leading text match is first and doesn't seek the video.
    findMatches(webView.get(), @"Birthday", noFindOptions, 1);
    EXPECT_NEAR(waitForVideoCurrentTimeNear(webView.get(), 0.0), 0.0, 0.1);

    // Find-next walks into the cue run, seeking to each cue in turn.
    findMatches(webView.get(), @"Birthday", noFindOptions, 1);
    EXPECT_NEAR(waitForVideoCurrentTimeNear(webView.get(), 1.0), 1.0, 0.1);
    findMatches(webView.get(), @"Birthday", noFindOptions, 1);
    EXPECT_NEAR(waitForVideoCurrentTimeNear(webView.get(), 2.0), 2.0, 0.1);
    findMatches(webView.get(), @"Birthday", noFindOptions, 1);
    EXPECT_NEAR(waitForVideoCurrentTimeNear(webView.get(), 3.0), 3.0, 0.1);

    // The trailing text match is past the cues, so the playhead stays at the last cue.
    findMatches(webView.get(), @"Birthday", noFindOptions, 1);
    EXPECT_NEAR(waitForVideoCurrentTimeNear(webView.get(), 3.0), 3.0, 0.1);
}

TEST(WebKit, FindInPageVideoCaptionCueInSubframe)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 320, 500) configuration:configurationWithFindInVideoEnabled()]);

    // Main-frame text followed by a caption cue on a video inside a same-origin subframe.
    NSString *markup = @"<p>Birthday</p>"
        "<iframe srcdoc=\"<video src='test.mp4'></video>"
        "<script>const track = document.querySelector('video').addTextTrack('captions', 'English', 'en'); track.mode = 'showing'; track.addCue(new VTTCue(2, 3, 'Happy Birthday'));</script>\"></iframe>";
    [webView loadHTMLString:markup baseURL:[NSBundle.test_resourcesBundle resourceURL]];
    [webView _test_waitForDidFinishNavigation];

    // Caret at the start of the main-frame text, then find-next steps into the subframe cue.
    [webView objectByEvaluatingJavaScript:
        @"let p = document.querySelector('p'); document.getSelection().setBaseAndExtent(p, 0, p, 0)"];

    findMatches(webView.get(), @"Birthday", noFindOptions, 1);
    findMatches(webView.get(), @"Birthday", noFindOptions, 1);

    // Stepping into the subframe cue seeks that subframe's video to the cue start at 2s.
    double currentTime = 0;
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        currentTime = [[webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').contentDocument.querySelector('video').currentTime"] doubleValue];
        if (currentTime > 1.9 && currentTime < 2.1)
            break;
        [webView waitForNextPresentationUpdate];
    }
    EXPECT_NEAR(currentTime, 2.0, 0.1);
}

static void seekAndPlaceCaretBeforeVideo(TestWKWebView *webView, double seekTime)
{
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:
        @"document.querySelector('video').currentTime = %f;"
        "let p = document.querySelectorAll('p')[0]; document.getSelection().setBaseAndExtent(p, 1, p, 1)", seekTime]];
}

static void seekAndPlaceCaretAfterVideo(TestWKWebView *webView, double seekTime)
{
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:
        @"document.querySelector('video').currentTime = %f;"
        "let p = document.querySelectorAll('p')[1]; document.getSelection().setBaseAndExtent(p, 0, p, 0)", seekTime]];
}

TEST(WebKit, FindInPageVideoCaptionNearestCueForward)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 320, 500) configuration:configurationWithFindInVideoEnabled()]);
    [webView loadTestPageNamed:@"video-with-caption-cues"];
    [webView _test_waitForDidFinishNavigation];

    // Playhead at 1.5, forward seeks to the next cue at 2s.
    seekAndPlaceCaretBeforeVideo(webView.get(), 1.5);
    findMatches(webView.get(), @"Birthday", noFindOptions, 1);
    EXPECT_NEAR(waitForVideoCurrentTimeNear(webView.get(), 2.0), 2.0, 0.1);
}

TEST(WebKit, FindInPageVideoCaptionNearestCueBackward)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 320, 500) configuration:configurationWithFindInVideoEnabled()]);
    [webView loadTestPageNamed:@"video-with-caption-cues"];
    [webView _test_waitForDidFinishNavigation];

    // Playhead at 1.5, backward seeks to the previous cue at 1s.
    seekAndPlaceCaretAfterVideo(webView.get(), 1.5);
    findMatches(webView.get(), @"Birthday", backwardsFindOptions, 1);
    EXPECT_NEAR(waitForVideoCurrentTimeNear(webView.get(), 1.0), 1.0, 0.1);
}

TEST(WebKit, FindInPageVideoCaptionNearestCuePastAllForward)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 320, 500) configuration:configurationWithFindInVideoEnabled()]);
    [webView loadTestPageNamed:@"video-with-caption-cues"];
    [webView _test_waitForDidFinishNavigation];

    // Playhead past every cue, forward falls back to the last cue at 3s.
    seekAndPlaceCaretBeforeVideo(webView.get(), 5.0);
    findMatches(webView.get(), @"Birthday", noFindOptions, 1);
    EXPECT_NEAR(waitForVideoCurrentTimeNear(webView.get(), 3.0), 3.0, 0.1);
}

TEST(WebKit, FindInPageVideoCaptionNearestCueBeforeAllBackward)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 320, 500) configuration:configurationWithFindInVideoEnabled()]);
    [webView loadTestPageNamed:@"video-with-caption-cues"];
    [webView _test_waitForDidFinishNavigation];

    // Playhead before every cue, backward falls back to the first cue at 1s.
    seekAndPlaceCaretAfterVideo(webView.get(), 0.0);
    findMatches(webView.get(), @"Birthday", backwardsFindOptions, 1);
    EXPECT_NEAR(waitForVideoCurrentTimeNear(webView.get(), 1.0), 1.0, 0.1);
}

#endif // ENABLE(VIDEO)

#endif // !PLATFORM(IOS_FAMILY)

#if HAVE(UIFINDINTERACTION)

// FIXME: (rdar://95125552) Remove conformance to _UITextSearching.
@interface WKWebView () <UITextSearching>
- (void)didBeginTextSearchOperation;
- (void)didEndTextSearchOperation;
@end

@interface FindInPageTestWKWebView : TestWKWebView
- (void)overrideSupportsTextReplacement:(BOOL)supportsTextReplacement;
@end

@implementation FindInPageTestWKWebView {
    std::optional<BOOL> _supportsTextReplacementOverride;
}

- (instancetype)initWithFrame:(CGRect)frame configuration:(WKWebViewConfiguration *)configuration
{
    if (!(self = [super initWithFrame:frame configuration:configuration]))
        return nil;

    self.findInteractionEnabled = YES;
    return self;
}

- (void)overrideSupportsTextReplacement:(BOOL)supportsTextReplacement
{
    _supportsTextReplacementOverride = supportsTextReplacement;
}

- (BOOL)supportsTextReplacement
{
    return _supportsTextReplacementOverride.value_or(super.supportsTextReplacement);
}

@end

static void traverseLayerTree(CALayer *layer, void(^block)(CALayer *))
{
    for (CALayer *child in layer.sublayers)
        traverseLayerTree(child, block);
    block(layer);
}

static size_t overlayCount(WKWebView *webView)
{
    __block size_t count = 0;
    traverseLayerTree([webView layer], ^(CALayer *layer) {
        if ([layer.name containsString:@"Overlay content"])
            count++;
    });
    return count;
}

TEST(WebKit, FindInPage)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"Birthday", searchOptions.get(), 360UL);
}

TEST(WebKit, FindInPageCaseInsensitive)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"birthday", searchOptions.get(), 0UL);

    [searchOptions setStringCompareOptions:NSCaseInsensitiveSearch];
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"birthday", searchOptions.get(), 360UL);
}

TEST(WebKit, FindInPageStartsWith)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);

    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"Birth", searchOptions.get(), 360UL);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"day", searchOptions.get(), 360UL);

    [searchOptions setWordMatchMethod:UITextSearchMatchMethodStartsWith];

    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"Birth", searchOptions.get(), 360UL);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"day", searchOptions.get(), 0UL);
}

TEST(WebKit, FindInPageFullWord)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);

    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"Birth", searchOptions.get(), 360UL);

    [searchOptions setWordMatchMethod:UITextSearchMatchMethodFullWord];

    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"Birthday", searchOptions.get(), 360UL);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"Birth", searchOptions.get(), 0UL);
}

#if ENABLE(VIDEO)

TEST(WebKit, FindInPageVideoCaptionCues)
{
    RetainPtr webView = adoptNS([[FindInPageTestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500) configuration:configurationWithFindInVideoEnabled()]);
    [webView loadTestPageNamed:@"lots-of-text-and-video"];
    [webView _test_waitForDidFinishNavigation];

    // Return the page-text matches and the caption cues together.
    RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);
    testPerformTextSearchWithQueryStringInWebView(webView, @"Birthday", searchOptions, 375UL);
    testPerformTextSearchWithQueryStringInWebView(webView, @"day", searchOptions, 375UL);
}

static double currentTimeAfterHighlighting(TestWKWebView *webView, UITextRange *range, double expectedTime)
{
    // Highlighting a cue seeks the video asynchronously.
    [webView decorateFoundTextRange:range inDocument:nil usingStyle:(UITextSearchFoundTextStyle)_UIFoundTextStyleHighlighted];
    return waitForVideoCurrentTimeNear(webView, expectedTime);
}

TEST(WebKit, FindInPageVideoCaptionCueSeeksVideo)
{
    RetainPtr configuration = configurationWithFindInVideoEnabled();
    [configuration setMediaTypesRequiringUserActionForPlayback:WKAudiovisualMediaTypeNone];
    [configuration setAllowsInlineMediaPlayback:YES];
    RetainPtr webView = adoptNS([[FindInPageTestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500) configuration:configuration]);
    [webView addToTestWindow];

    [webView loadTestPageNamed:@"video-with-caption-cues"];
    [webView _test_waitForDidFinishNavigation];

    // Start playback under a user gesture so iOS loads the media, then pause and rewind to 0.
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"const video = document.querySelector('video'); video.muted = true; video.play(); true" inFrame:nil];

    __block bool ready = false;
    [webView callAsyncJavaScript:@"const video = document.querySelector('video'); const start = Date.now(); while (video.readyState < HTMLMediaElement.HAVE_METADATA && Date.now() - start < 8000) await new Promise(resolve => setTimeout(resolve, 50)); video.pause(); video.currentTime = 0;" arguments:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
        ready = true;
    }];
    TestWebKitAPI::Util::run(&ready);
    __block bool finishedSearching = false;
    RetainPtr aggregator = adoptNS([[TestSearchAggregator alloc] initWithCompletionHandler:^{
        finishedSearching = true;
    }]);
    [webView performTextSearchWithQueryString:@"Birthday" usingOptions:adoptNS([[UITextSearchOptions alloc] init]) resultAggregator:aggregator];
    TestWebKitAPI::Util::run(&finishedSearching);

    EXPECT_EQ([aggregator count], 5UL);
    // Matches arrive in report order (DOM, then cues). Sort into document order like UIFindInteraction does.
    RetainPtr ranges = [[[aggregator allFoundRanges] array] sortedArrayUsingComparator:^NSComparisonResult(UITextRange *a, UITextRange *b) {
        return [webView compareFoundRange:a toRange:b inDocument:nil];
    }];

    [webView didBeginTextSearchOperation];

    // Navigating to a caption cue seeks the video to its start time and text matches don't seek
    EXPECT_NEAR(currentTimeAfterHighlighting(webView, [ranges objectAtIndex:0], 0.0), 0.0, 0.1);
    EXPECT_NEAR(currentTimeAfterHighlighting(webView, [ranges objectAtIndex:1], 1.0), 1.0, 0.1);
    EXPECT_NEAR(currentTimeAfterHighlighting(webView, [ranges objectAtIndex:2], 2.0), 2.0, 0.1);
    EXPECT_NEAR(currentTimeAfterHighlighting(webView, [ranges objectAtIndex:3], 3.0), 3.0, 0.1);
    EXPECT_NEAR(currentTimeAfterHighlighting(webView, [ranges objectAtIndex:4], 3.0), 3.0, 0.1);
}

TEST(WebKit, FindInPageVideoCaptionCuesInSubframe)
{
    RetainPtr webView = adoptNS([[FindInPageTestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500) configuration:configurationWithFindInVideoEnabled()]);

    // Interleave main-frame text and videos with a same-origin subframe that also holds a video
    NSString *markup = @"Birthday"
        "<video src='test.mp4'></video>"
        "Birthday"
        "<iframe srcdoc=\"<video src='test.mp4'></video>"
        "<script>const track = document.querySelector('video').addTextTrack('captions', 'English', 'en'); track.mode = 'showing'; track.addCue(new VTTCue(1, 2, 'Happy Birthday'));</script>\"></iframe>"
        "Birthday"
        "<video src='test.mp4'></video>"
        "Birthday"
        "<script>for (const video of document.querySelectorAll('video')) { const track = video.addTextTrack('captions', 'English', 'en'); track.mode = 'showing'; track.addCue(new VTTCue(1, 2, 'Happy Birthday')); }</script>";
    [webView loadHTMLString:markup baseURL:[NSBundle.test_resourcesBundle resourceURL]];
    [webView _test_waitForDidFinishNavigation];

    RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);
    testPerformTextSearchWithQueryStringInWebView(webView, @"Birthday", searchOptions, 7UL);
}

#endif // ENABLE(VIDEO)

TEST(WebKit, FindInPageDoNotCrashWhenUsingMutableString)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    __block bool finishedSearching = false;
    RetainPtr aggregator = adoptNS([[TestSearchAggregator alloc] initWithCompletionHandler:^{
        finishedSearching = true;
    }]);

    {
        RetainPtr searchString = adoptNS([[NSMutableString alloc] initWithString:@"Birthday"]);
        RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);

        [webView performTextSearchWithQueryString:searchString.get() usingOptions:searchOptions.get() resultAggregator:aggregator.get()];
    }

    TestWebKitAPI::Util::run(&finishedSearching);

    EXPECT_EQ([aggregator count], 360UL);
}

TEST(WebKit, FindAndReplace)
{
    NSString *originalContent = @"Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua.";
    NSString *searchString = @"dolor";
    NSString *replacementString = @"colour";
    NSString *replacedContent = [originalContent stringByReplacingOccurrencesOfString:searchString withString:replacementString];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView _setFindInteractionEnabled:YES];
    [webView synchronouslyLoadHTMLString:[NSString stringWithFormat:@"<p>%@</p>", originalContent]];

    auto ranges = textRangesForQueryString(webView.get(), searchString);

    [webView _setEditable:NO];
    for (UITextRange *range in [ranges reverseObjectEnumerator])
        [webView replaceFoundTextInRange:range inDocument:nil withText:replacementString];

    [webView waitForNextPresentationUpdate];

    EXPECT_WK_STREQ(originalContent, [webView stringByEvaluatingJavaScript:@"document.body.innerText"]);

    [webView _setEditable:YES];
    for (UITextRange *range in [ranges reverseObjectEnumerator])
        [webView replaceFoundTextInRange:range inDocument:nil withText:replacementString];

    [webView waitForNextPresentationUpdate];

    EXPECT_WK_STREQ(replacedContent, [webView stringByEvaluatingJavaScript:@"document.body.innerText"]);
}

TEST(WebKit, FindInteraction)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);

    EXPECT_NULL([webView _findInteraction]);

    [webView _setFindInteractionEnabled:YES];
    EXPECT_NOT_NULL([webView _findInteraction]);

    [webView _setFindInteractionEnabled:NO];
    EXPECT_NULL([webView _findInteraction]);

    EXPECT_NULL([webView findInteraction]);

    [webView setFindInteractionEnabled:YES];
    EXPECT_NOT_NULL([webView findInteraction]);

    [webView setFindInteractionEnabled:NO];
    EXPECT_NULL([webView findInteraction]);
}

TEST(WebKit, FindAndHighlightDifferentWebViews)
{
    auto createAndSetUpWebView = []() {
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
        [webView setFindInteractionEnabled:YES];
        [webView synchronouslyLoadHTMLString:[NSString stringWithFormat:@"<p>Test</p><iframe src='data:text/html,<p>Test</p>'></iframe>"]];
        return webView;
    };

    auto webViewForSearch = createAndSetUpWebView();
    auto ranges = textRangesForQueryString(webViewForSearch.get(), @"Test");

    auto webViewForHighlight = createAndSetUpWebView();

    __block bool retrievedRect = false;
    [webViewForHighlight _requestRectForFoundTextRange:[ranges objectAtIndex:0] completionHandler:^(CGRect rect) {
        EXPECT_TRUE(CGRectEqualToRect(rect, CGRectMake(8, 8, 27, 18)));
        retrievedRect = true;
    }];
    TestWebKitAPI::Util::run(&retrievedRect);

    retrievedRect = false;
    [webViewForHighlight _requestRectForFoundTextRange:[ranges objectAtIndex:1] completionHandler:^(CGRect rect) {
        EXPECT_TRUE(CGRectEqualToRect(rect, CGRectMake(18, 52, 27, 18)));
        retrievedRect = true;
    }];
    TestWebKitAPI::Util::run(&retrievedRect);
}

TEST(WebKit, RequestRectForFoundTextRange)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView synchronouslyLoadHTMLString:@"<iframe srcdoc='<p>Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. Tellus in metus vulputate eu scelerisque felis imperdiet. Mi quis hendrerit dolor magna eget est lorem ipsum dolor. In cursus turpis massa tincidunt dui ut ornare. Sapien et ligula ullamcorper malesuada. Maecenas volutpat blandit aliquam etiam erat. Turpis egestas integer eget aliquet nibh praesent tristique. Ipsum dolor sit amet consectetur adipiscing. Tellus cras adipiscing enim eu turpis egestas pretium aenean pharetra. Sem fringilla ut morbi tincidunt augue interdum velit euismod. Habitant morbi tristique senectus et netus. Aenean euismod elementum nisi quis. Facilisi nullam vehicula ipsum a. Elementum facilisis leo vel fringilla. Molestie nunc non blandit massa enim. Orci ac auctor augue mauris. Pellentesque pulvinar pellentesque habitant morbi tristique senectus et. Magnis dis parturient montes nascetur ridiculus mus mauris vitae. Id leo in vitae turpis massa sed. Netus et malesuada fames ac turpis egestas sed tempus. Morbi quis commodo odio aenean sed adipiscing diam donec. Sit amet purus gravida quis blandit turpis. Odio euismod lacinia at quis risus sed vulputate. Varius duis at consectetur lorem donec massa. Sit amet consectetur adipiscing elit pellentesque habitant. Feugiat in fermentum posuere urna nec tincidunt praesent.</p>'></iframe>"];

    auto ranges = textRangesForQueryString(webView.get(), @"Sapien");

    __block bool done = false;
    [webView _requestRectForFoundTextRange:[ranges firstObject] completionHandler:^(CGRect rect) {
        EXPECT_TRUE(CGRectEqualToRect(rect, CGRectMake(252, 134, 44, 18)));
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    ranges = textRangesForQueryString(webView.get(), @"fermentum");

    done = false;
    [webView _requestRectForFoundTextRange:[ranges firstObject] completionHandler:^(CGRect rect) {
        EXPECT_TRUE(CGRectEqualToRect(rect, CGRectMake(229, 584, 72, 18)));
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    [webView scrollRangeToVisible:[ranges firstObject] inDocument:nil];
    done = false;
    [webView _requestRectForFoundTextRange:[ranges firstObject] completionHandler:^(CGRect rect) {
        EXPECT_TRUE(CGRectEqualToRect(rect, CGRectMake(229, 108, 72, 18)));
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(WebKit, ScrollToFoundRangeWithExistingSelection)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);
    [webView synchronouslyLoadHTMLString:@"<meta name='viewport' content='width=device-width,initial-scale=1'><div contenteditable><p>Top</p><p style='margin-top: 800px'>Bottom</p></div>"];
    [webView objectByEvaluatingJavaScript:@"let p = document.querySelector('p'); document.getSelection().setBaseAndExtent(p, 0, p, 1)"];

    RetainPtr scrollViewDelegate = adoptNS([[TestScrollViewDelegate alloc] init]);
    [webView scrollView].delegate = scrollViewDelegate.get();

    auto ranges = textRangesForQueryString(webView.get(), @"Bottom");
    [webView scrollRangeToVisible:[ranges firstObject] inDocument:nil];

    TestWebKitAPI::Util::run(&scrollViewDelegate->_finishedScrolling);
    EXPECT_TRUE(CGPointEqualToPoint([webView scrollView].contentOffset, CGPointMake(0, 660)));
}

TEST(WebKit, ScrollToFoundRangeDoesNotFocusElement)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);
    [webView synchronouslyLoadHTMLString:@"<meta name='viewport' content='width=device-width,initial-scale=1'><input id='input'><div id='editor' contenteditable><p>Top</p><p style='margin-top: 800px'>Bottom</p></div>"];

    RetainPtr scrollViewDelegate = adoptNS([[TestScrollViewDelegate alloc] init]);
    [webView scrollView].delegate = scrollViewDelegate.get();

    bool inputFocused = false;

    RetainPtr inputDelegate = adoptNS([TestInputDelegate new]);
    [inputDelegate setFocusStartsInputSessionPolicyHandler:[&inputFocused] (WKWebView *, id<_WKFocusedElementInfo> focusedElementInfo) -> _WKFocusStartsInputSessionPolicy {
        switch (focusedElementInfo.type) {
        case WKInputTypeText:
            inputFocused = true;
            break;
        default:
            ADD_FAILURE() << "Unexpected focus change.";
            break;
        }

        return _WKFocusStartsInputSessionPolicyAllow;
    }];
    [webView _setInputDelegate:inputDelegate.get()];

#if PLATFORM(IOS_FAMILY)
    [webView focusInWindow];
    [webView waitForNextPresentationUpdate];
#endif
    [webView evaluateJavaScript:@"document.getElementById('input').focus()" completionHandler:nil];
    TestWebKitAPI::Util::run(&inputFocused);

    auto ranges = textRangesForQueryString(webView.get(), @"Bottom");
    [webView scrollRangeToVisible:[ranges firstObject] inDocument:nil];

    TestWebKitAPI::Util::run(&scrollViewDelegate->_finishedScrolling);
}

TEST(WebKit, ScrollToFoundRangeRepeated)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);
    [webView synchronouslyLoadHTMLString:@"<meta name='viewport' content='width=device-width,initial-scale=1'><div contenteditable><p>Top</p><p style='margin-top: 800px'>Bottom</p></div>"];
    [webView objectByEvaluatingJavaScript:@"let p = document.querySelector('p'); document.getSelection().setBaseAndExtent(p, 0, p, 1)"];

    RetainPtr scrollViewDelegate = adoptNS([[TestScrollViewDelegate alloc] init]);
    [webView scrollView].delegate = scrollViewDelegate.get();

    auto ranges = textRangesForQueryString(webView.get(), @"Bottom");
    [webView scrollRangeToVisible:[ranges firstObject] inDocument:nil];

    TestWebKitAPI::Util::run(&scrollViewDelegate->_finishedScrolling);

    EXPECT_TRUE(CGPointEqualToPoint([webView scrollView].contentOffset, CGPointMake(0, 660)));

    [webView scrollRangeToVisible:[ranges firstObject] inDocument:nil];

    [webView waitForNextPresentationUpdate];

    EXPECT_TRUE(CGPointEqualToPoint([webView scrollView].contentOffset, CGPointMake(0, 660)));
}

TEST(WebKit, ScrollToFoundRangeAtTopWithContentInsets)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);
    [webView scrollView].contentInset = UIEdgeInsetsMake(30, 0, 0, 0);
    [webView synchronouslyLoadHTMLString:@"<meta name='viewport' content='width=device-width,initial-scale=1'><div contenteditable><p>Top</p><p style='margin-top: 800px'>Bottom</p></div>"];
    [webView objectByEvaluatingJavaScript:@"let p = document.querySelector('p'); document.getSelection().setBaseAndExtent(p, 0, p, 1)"];

    auto ranges = textRangesForQueryString(webView.get(), @"Top");
    [webView scrollRangeToVisible:[ranges firstObject] inDocument:nil];

    TestWebKitAPI::Util::runFor(500_ms);
    EXPECT_TRUE(CGPointEqualToPoint([webView scrollView].contentOffset, CGPointMake(0, -[webView scrollView].contentInset.top)));
}

TEST(WebKit, ScrollToFoundRangeAtTopWithObscuredContentInsets)
{
    UIEdgeInsets obscuredInsets = UIEdgeInsetsMake(30, 0, 0, 0);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);
    [webView scrollView].contentInset = obscuredInsets;
    [webView _setObscuredInsets:obscuredInsets];
    [webView synchronouslyLoadHTMLString:@"<meta name='viewport' content='width=device-width,initial-scale=1'><div contenteditable><p>Top</p><p style='margin-top: 800px'>Bottom</p></div>"];
    [webView objectByEvaluatingJavaScript:@"let p = document.querySelector('p'); document.getSelection().setBaseAndExtent(p, 0, p, 1)"];

    CGPoint initialContentOffset = CGPointMake(0, -30);
    [webView scrollView].contentOffset = initialContentOffset;

    auto ranges = textRangesForQueryString(webView.get(), @"Top");
    [webView scrollRangeToVisible:[ranges firstObject] inDocument:nil];

    TestWebKitAPI::Util::runFor(500_ms);
    EXPECT_TRUE(CGPointEqualToPoint([webView scrollView].contentOffset, initialContentOffset));
}

TEST(WebKit, ScrollToFoundRangeInNonScrollableIframe)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 400)]);
    [webView synchronouslyLoadHTMLString:@"<meta name='viewport' content='width=device-width,initial-scale=1'><iframe id='frame' scrolling='no' srcdoc='<style> p { margin-bottom: 800px; } </style><p>Top</p><p>Bottom</p>'></iframe>"];

    EXPECT_WK_STREQ("0", [webView stringByEvaluatingJavaScript:@"document.getElementById('frame').contentWindow.scrollY"]);

    RetainPtr ranges = textRangesForQueryString(webView.get(), @"Bottom");
    [webView scrollRangeToVisible:[ranges firstObject] inDocument:nil];

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"document.getElementById('frame').contentWindow.scrollY"] isEqualToString:@"768"];
    }));
    EXPECT_WK_STREQ("768", [webView stringByEvaluatingJavaScript:@"document.getElementById('frame').contentWindow.scrollY"]);
}

TEST(WebKit, ScrollToUserSelectNoneFoundRange)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 300, 400)]);

    [webView synchronouslyLoadHTMLString:@"<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<p style='-webkit-user-select: none; height:500px'>findme</p>"
    "<p style='-webkit-user-select: none; height:500px'>findme</p>"
    "<p style='-webkit-user-select: none; height:500px'>findme</p>"
    "<p style='-webkit-user-select: none; height:500px'>findme</p>"
    "<p style='-webkit-user-select: none; height:500px'>findme</p>"
    "<p style='-webkit-user-select: none; height:500px'>findme</p>"
    ];

    RetainPtr scrollViewDelegate = adoptNS([[TestScrollViewDelegate alloc] init]);
    [webView scrollView].delegate = scrollViewDelegate.get();

    EXPECT_TRUE(CGPointEqualToPoint([webView scrollView].contentOffset, CGPointMake(0, 0)));

    RetainPtr ranges = textRangesForQueryString(webView.get(), @"findme");
    [webView scrollRangeToVisible: [ranges lastObject] inDocument:nil];

    TestWebKitAPI::Util::run(&scrollViewDelegate->_finishedScrolling);

    EXPECT_TRUE(CGPointEqualToPoint([webView scrollView].contentOffset, CGPointMake(0, 2397)));
}

TEST(WebKit, CannotHaveMultipleFindOverlays)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_EQ(overlayCount(webView.get()), 0U);

    [webView didBeginTextSearchOperation];

    // Wait for two presentation updates, as the document overlay root layer is
    // created lazily.
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ(overlayCount(webView.get()), 1U);

    [webView didEndTextSearchOperation];
    [webView didBeginTextSearchOperation];

    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ(overlayCount(webView.get()), 1U);
}

static void runFindOverlayCloseWebViewCrashTest(WKWebViewConfiguration *configuration)
{
    RetainPtr webView { adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200) configuration:configuration]) };
    [webView setFindInteractionEnabled:YES];

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    auto *findInteraction = [webView findInteraction];
    [findInteraction presentFindNavigatorShowingReplace:NO];

    // Wait for two presentation updates, as the document overlay root layer is
    // created lazily.
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ(overlayCount(webView.get()), 1U);

    [webView _close];
    [webView removeFromSuperview];
}

TEST(WebKit, FindOverlayCloseWebViewCrash)
{
    runFindOverlayCloseWebViewCrashTest(adoptNS([[WKWebViewConfiguration alloc] init]));
}

TEST(WebKit, FindOverlayCloseWebViewCrashWithFindOverlayInUIProcess)
{
    runFindOverlayCloseWebViewCrashTest(TestWebKitAPI::configurationWithFindOverlayInUIProcess());
}

static void runFindOverlaySPITest(WKWebViewConfiguration *configuration)
{
    RetainPtr findDelegate = adoptNS([[TestFindDelegate alloc] init]);

    RetainPtr webView { adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200) configuration:configuration]) };
    [webView _setFindDelegate:findDelegate.get()];

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]];
    [webView loadRequest:request];
    [webView _test_waitForDidFinishNavigation];

    bool done = false;
    [findDelegate setDidAddLayerForFindOverlayHandler:[&done] {
        done = true;
    }];
    [webView _addLayerForFindOverlay];

    TestWebKitAPI::Util::run(&done);
    EXPECT_NOT_NULL([webView _layerForFindOverlay]);

    done = false;
    [findDelegate setDidAddLayerForFindOverlayHandler:nil];
    [findDelegate setDidRemoveLayerForFindOverlayHandler:[&done] {
        done = true;
    }];

    [webView _removeLayerForFindOverlay];
    TestWebKitAPI::Util::run(&done);
    EXPECT_NULL([webView _layerForFindOverlay]);

    done = false;
    [findDelegate setDidAddLayerForFindOverlayHandler:[&done] {
        done = true;
    }];

    [webView _addLayerForFindOverlay];
    [webView _addLayerForFindOverlay];
    TestWebKitAPI::Util::run(&done);
    EXPECT_NOT_NULL([webView _layerForFindOverlay]);
    EXPECT_EQ(overlayCount(webView.get()), 1U);
}

TEST(WebKit, FindOverlaySPI)
{
    runFindOverlaySPITest(adoptNS([[WKWebViewConfiguration alloc] init]));
}

TEST(WebKit, FindOverlaySPIWithFindOverlayInUIProcess)
{
    runFindOverlaySPITest(TestWebKitAPI::configurationWithFindOverlayInUIProcess());
}

TEST(WebKit, FindDelegateRemovesLayerForFindOverlayWhenAddedWithFindOverlayInUIProcess)
{
    RetainPtr findDelegate { adoptNS([[TestFindDelegate alloc] init]) };
    RetainPtr webView { adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200) configuration:TestWebKitAPI::configurationWithFindOverlayInUIProcess()]) };
    [webView _setFindDelegate:findDelegate];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"lots-of-text" withExtension:@"html"]]];
    [webView _test_waitForDidFinishNavigation];

    bool didRemoveLayer { false };
    [findDelegate setDidAddLayerForFindOverlayHandler:[webView] {
        [webView _removeLayerForFindOverlay];
    }];
    [findDelegate setDidRemoveLayerForFindOverlayHandler:[&didRemoveLayer] {
        didRemoveLayer = true;
    }];
    [webView _addLayerForFindOverlay];
    TestWebKitAPI::Util::run(&didRemoveLayer);
    [webView waitForNextPresentationUpdate];
    EXPECT_NULL([webView _layerForFindOverlay]);
    EXPECT_TRUE(TestWebKitAPI::findOverlayLayerStates(webView).isEmpty());
}

static bool hasPerformedTextSearchWithQueryString = false;

#if ENABLE(UNIFIED_PDF)

TEST(WebKit, FindInUnifiedPDF)
{
    RetainPtr webView = adoptNS([[FindInPageTestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:TestWebKitAPI::configurationForWebViewTestingUnifiedPDF().get()]);

    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]];
    [webView loadRequest:request.get()];
    [webView _test_waitForDidFinishNavigation];

    RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);
    testPerformTextSearchWithQueryStringInWebView(webView.get(), @"555", searchOptions.get(), 2UL);

    hasPerformedTextSearchWithQueryString = false;
}

TEST(WebKit, FindInUnifiedPDFAfterReload)
{
    RetainPtr webView = adoptNS([[FindInPageTestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:TestWebKitAPI::configurationForWebViewTestingUnifiedPDF().get()]);

    auto searchForText = [&] {
        RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]];
        [webView loadRequest:request.get()];
        [webView _test_waitForDidFinishNavigation];

        RetainPtr findInteraction = [webView findInteraction];
        [findInteraction presentFindNavigatorShowingReplace:NO];
        [webView waitForNextPresentationUpdate];

        RetainPtr searchOptions = adoptNS([[UITextSearchOptions alloc] init]);
        testPerformTextSearchWithQueryStringInWebView(webView.get(), @"555", searchOptions.get(), 2UL);

        [findInteraction dismissFindNavigator];
        [webView waitForNextPresentationUpdate];

        hasPerformedTextSearchWithQueryString = false;
    };

    searchForText();
    searchForText();
}

TEST(WebKit, FindInUnifiedPDFAfterFindInPage)
{
    RetainPtr webView = adoptNS([[FindInPageTestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200) configuration:TestWebKitAPI::configurationForWebViewTestingUnifiedPDF().get()]);
    [webView synchronouslyLoadTestPageNamed:@"lots-of-text"];

    RetainPtr findInteraction = [webView findInteraction];
    [findInteraction presentFindNavigatorShowingReplace:NO];
    [webView waitForNextPresentationUpdate];

    [findInteraction dismissFindNavigator];
    [webView waitForNextPresentationUpdate];

    RetainPtr request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]];
    [webView loadRequest:request.get()];
    [webView _test_waitForDidFinishNavigation];

    [findInteraction presentFindNavigatorShowingReplace:NO];
    [webView waitForNextPresentationUpdate];

    [findInteraction dismissFindNavigator];
    [webView waitForNextPresentationUpdate];
}

#endif

TEST(WebKit, FindInteractionSupportsTextReplacement)
{
    RetainPtr webView = adoptNS([[FindInPageTestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 200, 200)]);
    [webView synchronouslyLoadTestPageNamed:@"lots-of-text"];

    auto findSessionSupportsReplacement = [&] {
        auto *findInteraction = [webView findInteraction];
        [findInteraction presentFindNavigatorShowingReplace:NO];
        [webView waitForNextPresentationUpdate];

        BOOL result = findInteraction.activeFindSession.supportsReplacement;
        EXPECT_EQ([webView canPerformAction:@selector(findAndReplace:) withSender:nil], result);
        [findInteraction dismissFindNavigator];
        [webView waitForNextPresentationUpdate];
        return result;
    };

    EXPECT_FALSE(findSessionSupportsReplacement());

    [webView _setEditable:YES];
    EXPECT_TRUE(findSessionSupportsReplacement());

    [webView overrideSupportsTextReplacement:NO];
    EXPECT_FALSE(findSessionSupportsReplacement());

    [webView _setEditable:NO];
    [webView overrideSupportsTextReplacement:YES];
    EXPECT_TRUE(findSessionSupportsReplacement());
}

#endif // HAVE(UIFINDINTERACTION)
