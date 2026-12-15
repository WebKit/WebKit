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

#if ENABLE(MEDIA_STREAM) && HAVE(WINDOW_CAPTURE)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "InstanceMethodSwizzler.h"
#import <WebKit/WKPagePrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFeature.h>
#import <wtf/BlockPtr.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

using DisplayCaptureDecisionHandler = void (^)(WKDisplayCapturePermissionDecision);

@interface TabCaptureUIDelegate : NSObject <WKUIDelegatePrivate>
@property (nonatomic, copy) void (^displayCaptureRequestHandler)(WKWebView *, DisplayCaptureDecisionHandler);
@end

@implementation TabCaptureUIDelegate

- (void)dealloc
{
    [_displayCaptureRequestHandler release];
    [super dealloc];
}

- (void)_webView:(WKWebView *)webView requestDisplayCapturePermissionForOrigin:(WKSecurityOrigin *)origin initiatedByFrame:(WKFrameInfo *)frame withSystemAudio:(BOOL)withSystemAudio decisionHandler:(DisplayCaptureDecisionHandler)decisionHandler
{
    _displayCaptureRequestHandler(webView, decisionHandler);
}

@end

namespace TestWebKitAPI {

class TabCaptureTest : public testing::Test {
public:
    void SetUp() override
    {
        m_configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        RetainPtr preferences = [m_configuration preferences];
        [preferences _setMediaCaptureRequiresSecureConnection:NO];
        [preferences _setMockCaptureDevicesEnabled:YES];
        [preferences _setScreenCaptureEnabled:YES];
        for (_WKFeature *feature in [WKPreferences _features]) {
            if ([feature.key isEqualToString:@"ScreenCaptureForTabEnabled"])
                [preferences _setEnabled:YES forFeature:feature];
        }
        [m_configuration _setMediaCaptureEnabled:YES];

        m_capturedWebView = createWebView(@"<body style='background-color: green'>Captured tab</body>");
    }

    void TearDown() override
    {
        for (auto& webView : m_capturingWebViews)
            [webView _setTabPickedForGetDisplayMediaForTesting:nil];
    }

protected:
    RetainPtr<TestWKWebView> createWebView(NSString *html)
    {
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 300) configuration:m_configuration addToWindow:YES]);
        [webView synchronouslyLoadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
        return webView;
    }

    RetainPtr<TestWKWebView> createCapturingWebView()
    {
        RetainPtr webView = createWebView(@"<body>Capturing page</body>");
        [webView _setTabPickedForGetDisplayMediaForTesting:m_capturedWebView];
        m_capturingWebViews.append(webView);
        m_capturingWebViewDelegates.append(setDisplayCaptureRequestHandler(webView, ^(WKWebView *, DisplayCaptureDecisionHandler decisionHandler) {
            decisionHandler(WKDisplayCapturePermissionDecisionTabPrompt);
        }));
        return webView;
    }

    static void startCapture(TestWKWebView *webView)
    {
        id readyState = [webView objectByCallingAsyncFunction:@"window.stream = await navigator.mediaDevices.getDisplayMedia({ video: true }); return window.stream.getVideoTracks()[0].readyState;" withArguments:nil];
        EXPECT_WK_STREQ(@"live", readyState);
    }

    static NSString *captureResult(TestWKWebView *webView)
    {
        return [webView objectByCallingAsyncFunction:@"try { window.stream = await navigator.mediaDevices.getDisplayMedia({ video: true }); return window.stream.getVideoTracks()[0].label; } catch (error) { return error.name; }" withArguments:nil];
    }

    // Calls getDisplayMedia, waits for the surface type prompt and answers it by clicking the button with the given title.
    static NSString *captureResultAfterClickingPromptButton(TestWKWebView *webView, NSString *buttonTitle)
    {
        __block RetainPtr<NSString> result;
        __block bool done = false;
        [webView callAsyncJavaScript:@"try { window.stream = await navigator.mediaDevices.getDisplayMedia({ video: true }); return window.stream.getVideoTracks()[0].label; } catch (error) { return error.name; }" arguments:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id value, NSError *) {
            result = value;
            done = true;
        }];

        EXPECT_TRUE(Util::waitFor([&] {
            return !![[webView window] attachedSheet];
        }));
        EXPECT_TRUE(clickButton([[[webView window] attachedSheet] contentView], buttonTitle));

        Util::run(&done);
        return result.autorelease();
    }

    static bool clickButton(NSView *view, NSString *title)
    {
        for (NSView *subview in view.subviews) {
            if (RetainPtr button = dynamic_objc_cast<NSButton>(subview); button && [[button title] isEqualToString:title]) {
                [button performClick:nil];
                return true;
            }
            if (clickButton(subview, title))
                return true;
        }
        return false;
    }

    RetainPtr<TabCaptureUIDelegate> setDisplayCaptureRequestHandler(TestWKWebView *webView, void (^handler)(WKWebView *, DisplayCaptureDecisionHandler))
    {
        RetainPtr delegate = adoptNS([[TabCaptureUIDelegate alloc] init]);
        [delegate setDisplayCaptureRequestHandler:handler];
        [webView setUIDelegate:delegate];
        return delegate;
    }

    // Has the delegate show the screen capture permission prompt for a getDisplayMedia request, and waits for the prompt to be visible.
    RetainPtr<TabCaptureUIDelegate> showScreenCapturePermissionPrompt(TestWKWebView *webView, std::optional<WKDisplayCapturePermissionDecision>& promptDecision)
    {
        auto* decision = &promptDecision;
        RetainPtr delegate = setDisplayCaptureRequestHandler(webView, ^(WKWebView *webView, DisplayCaptureDecisionHandler decisionHandler) {
            [webView _showScreenCapturePermissionPrompt:^(WKDisplayCapturePermissionDecision result) {
                *decision = result;
                decisionHandler(result);
            }];
        });

        [webView evaluateJavaScript:@"navigator.mediaDevices.getDisplayMedia({ video: true })" completionHandler:nil];
        EXPECT_TRUE(Util::waitFor([&] {
            return !![[webView window] attachedSheet];
        }));
        return delegate;
    }

    static void startSecondCapture(TestWKWebView *webView)
    {
        id readyState = [webView objectByCallingAsyncFunction:@"window.stream2 = await navigator.mediaDevices.getDisplayMedia({ video: true }); return window.stream2.getVideoTracks()[0].readyState;" withArguments:nil];
        EXPECT_WK_STREQ(@"live", readyState);
    }

    static NSString *videoTrackProperty(TestWKWebView *webView, NSString *expression)
    {
        return [webView stringByEvaluatingJavaScript:[NSString stringWithFormat:@"window.stream.getVideoTracks()[0].%@", expression]];
    }

    static NSString *visibilityState(TestWKWebView *webView)
    {
        return [webView stringByEvaluatingJavaScript:@"document.visibilityState"];
    }

    static bool waitForVisibilityState(TestWKWebView *webView, NSString *expectedVisibilityState)
    {
        return Util::waitFor([&] {
            return [visibilityState(webView) isEqualToString:expectedVisibilityState];
        });
    }

    static void setDisplayCaptureState(TestWKWebView *webView, WKDisplayCaptureState state)
    {
        bool done = false;
        [webView _setDisplayCaptureState:state completionHandler:[&] {
            done = true;
        }];
        Util::run(&done);
    }

    static bool waitForVideoTrackMuted(TestWKWebView *webView)
    {
        return Util::waitFor([&] {
            return [videoTrackProperty(webView, @"muted ? 'muted' : 'unmuted'") isEqualToString:@"muted"];
        });
    }

    static void startCountingFrames(TestWKWebView *webView)
    {
        [webView objectByCallingAsyncFunction:@""
            "window.frameCount = 0;"
            "const video = document.createElement('video');"
            "video.muted = true;"
            "video.srcObject = window.stream;"
            "document.body.appendChild(video);"
            "window.video = video;"
            "await video.play();"
            "const onFrame = () => { ++window.frameCount; video.requestVideoFrameCallback(onFrame); };"
            "video.requestVideoFrameCallback(onFrame);"
            "return true;" withArguments:nil];
    }

    static bool waitForNewFrames(TestWKWebView *webView)
    {
        auto frameCount = [[webView objectByEvaluatingJavaScript:@"window.frameCount"] intValue];
        return Util::waitFor([&] {
            return [[webView objectByEvaluatingJavaScript:@"window.frameCount"] intValue] > frameCount + 5;
        });
    }

    static NSString *videoFrameSize(TestWKWebView *webView)
    {
        return [webView stringByEvaluatingJavaScript:@"window.video.videoWidth + 'x' + window.video.videoHeight"];
    }

    static NSString *videoTrackSettingsSize(TestWKWebView *webView)
    {
        return [webView stringByEvaluatingJavaScript:@"(() => { const settings = window.stream.getVideoTracks()[0].getSettings(); return settings.width + 'x' + settings.height; })()"];
    }

    static NSString *videoTrackCapabilitiesMaximumSize(TestWKWebView *webView)
    {
        return [webView stringByEvaluatingJavaScript:@"(() => { const capabilities = window.stream.getVideoTracks()[0].getCapabilities(); return capabilities.width.max + 'x' + capabilities.height.max; })()"];
    }

    // Resizes the content of the captured tab, as if the window of the captured tab got resized.
    static void resizeCapturedContent(TestWKWebView *webView)
    {
        WKPageTriggerMockCaptureConfigurationChange([webView _pageRefForTransitionToWKWebView], false, false, true);
    }

    // The layer the tab capture window shows, or nil if there is none.
    static CALayer *tabCaptureWindowLayer()
    {
        for (NSWindow *window in [NSApp windows]) {
            if ([[window contentView] isKindOfClass:NSClassFromString(@"WKTabCaptureFlippedView")])
                return [[[window contentView] layer] sublayers].firstObject;
        }
        return nil;
    }

    RetainPtr<WKWebViewConfiguration> m_configuration;
    RetainPtr<TestWKWebView> m_capturedWebView;
    Vector<RetainPtr<TestWKWebView>> m_capturingWebViews;
    Vector<RetainPtr<TabCaptureUIDelegate>> m_capturingWebViewDelegates;
};

TEST_F(TabCaptureTest, PicksTab)
{
    RetainPtr webView = createCapturingWebView();
    startCapture(webView);

    EXPECT_WK_STREQ(@"Mock tab device 1", videoTrackProperty(webView, @"label"));
    EXPECT_WK_STREQ(@"browser", videoTrackProperty(webView, @"getSettings().displaySurface"));
}

TEST_F(TabCaptureTest, TabPromptDecisionPicksTab)
{
    RetainPtr webView = createCapturingWebView();
    RetainPtr delegate = setDisplayCaptureRequestHandler(webView, ^(WKWebView *, DisplayCaptureDecisionHandler decisionHandler) {
        decisionHandler(WKDisplayCapturePermissionDecisionTabPrompt);
    });

    EXPECT_WK_STREQ(@"Mock tab device 1", captureResult(webView));
    EXPECT_WK_STREQ(@"browser", videoTrackProperty(webView, @"getSettings().displaySurface"));
}

TEST_F(TabCaptureTest, TabPromptDecisionWithoutPickedTab)
{
    RetainPtr webView = createWebView(@"<body>Capturing page</body>");
    RetainPtr delegate = setDisplayCaptureRequestHandler(webView, ^(WKWebView *, DisplayCaptureDecisionHandler decisionHandler) {
        decisionHandler(WKDisplayCapturePermissionDecisionTabPrompt);
    });

    EXPECT_WK_STREQ(@"Mock tab device 1", captureResult(webView));
}

TEST_F(TabCaptureTest, UserChoosePromptDecisionPicksTab)
{
    RetainPtr webView = createCapturingWebView();
    RetainPtr delegate = setDisplayCaptureRequestHandler(webView, ^(WKWebView *, DisplayCaptureDecisionHandler decisionHandler) {
        decisionHandler(WKDisplayCapturePermissionDecisionUserChoosePrompt);
    });

    EXPECT_WK_STREQ(@"Mock tab device 1", captureResultAfterClickingPromptButton(webView, @"Allow to Share Tab"));
}

TEST_F(TabCaptureTest, UserChoosePromptDecisionPicksScreen)
{
    RetainPtr webView = createWebView(@"<body>Capturing page</body>");
    RetainPtr delegate = setDisplayCaptureRequestHandler(webView, ^(WKWebView *, DisplayCaptureDecisionHandler decisionHandler) {
        decisionHandler(WKDisplayCapturePermissionDecisionUserChoosePrompt);
    });

    EXPECT_WK_STREQ(@"Mock screen device 1", captureResultAfterClickingPromptButton(webView, @"Allow to Share Window or Screen"));
}

TEST_F(TabCaptureTest, UserChoosePromptDecisionIsDenied)
{
    RetainPtr webView = createWebView(@"<body>Capturing page</body>");
    RetainPtr delegate = setDisplayCaptureRequestHandler(webView, ^(WKWebView *, DisplayCaptureDecisionHandler decisionHandler) {
        decisionHandler(WKDisplayCapturePermissionDecisionUserChoosePrompt);
    });

    EXPECT_WK_STREQ(@"NotAllowedError", captureResultAfterClickingPromptButton(webView, @"Don’t Allow"));
}

TEST_F(TabCaptureTest, WindowOrScreenPromptDecisionPicksScreen)
{
    RetainPtr webView = createWebView(@"<body>Capturing page</body>");
    RetainPtr delegate = setDisplayCaptureRequestHandler(webView, ^(WKWebView *, DisplayCaptureDecisionHandler decisionHandler) {
        decisionHandler(WKDisplayCapturePermissionDecisionWindowOrScreenPrompt);
    });

    EXPECT_WK_STREQ(@"Mock screen device 1", captureResult(webView));
}

TEST_F(TabCaptureTest, ScreenCapturePermissionPromptWithoutRequest)
{
    RetainPtr webView = createWebView(@"<body>No request</body>");
    __block std::optional<WKDisplayCapturePermissionDecision> promptDecision;
    [webView _showScreenCapturePermissionPrompt:^(WKDisplayCapturePermissionDecision decision) {
        promptDecision = decision;
    }];
    EXPECT_EQ(promptDecision, WKDisplayCapturePermissionDecisionDeny);
}

TEST_F(TabCaptureTest, CapturedContent)
{
    RetainPtr webView = createCapturingWebView();
    startCapture(webView);

    [webView objectByCallingAsyncFunction:@""
        "window.video = document.createElement('video');"
        "video.muted = true;"
        "video.srcObject = window.stream;"
        "document.body.appendChild(video);"
        "await video.play();"
        "return true;" withArguments:nil];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"`${video.videoWidth}x${video.videoHeight}`"] isEqualToString:@"1280x600"];
    }));
    EXPECT_WK_STREQ(@"1280x600", [webView stringByEvaluatingJavaScript:@"`${video.videoWidth}x${video.videoHeight}`"]);

    // The mock tab device renders a blue background with a row of colored boxes, see MockRealtimeVideoSource.
    NSString *errors = [webView stringByEvaluatingJavaScript:@""
        "(() => {"
        "    const canvas = document.createElement('canvas');"
        "    canvas.width = video.videoWidth;"
        "    canvas.height = video.videoHeight;"
        "    const context = canvas.getContext('2d');"
        "    context.drawImage(video, 0, 0);"
        "    const boxSize = canvas.width * 0.035;"
        "    const boxCenterY = canvas.height * 0.6 + boxSize + 2 + (boxSize + 1) / 2;"
        "    const boxCenterX = index => boxSize + (index + 0.5) * (boxSize + 1);"
        "    const expectedColors = ["
        "        ['background', canvas.width * 0.6, canvas.height * 0.45, [0, 0, 255]],"
        "        ['white', boxCenterX(0), boxCenterY, [255, 255, 255]],"
        "        ['yellow', boxCenterX(1), boxCenterY, [255, 255, 0]],"
        "        ['cyan', boxCenterX(2), boxCenterY, [0, 255, 255]],"
        "        ['red', boxCenterX(5), boxCenterY, [255, 0, 0]],"
        "    ];"
        "    const errors = [];"
        "    for (const [name, x, y, expected] of expectedColors) {"
        "        const actual = Array.from(context.getImageData(Math.floor(x), Math.floor(y), 1, 1).data.slice(0, 3));"
        "        if (actual.some((value, index) => Math.abs(value - expected[index]) > 20))"
        "            errors.push(`${name} is ${actual}`);"
        "    }"
        "    return errors.join(', ');"
        "})()"];
    EXPECT_WK_STREQ(@"", errors);

    [webView stringByEvaluatingJavaScript:@"window.stream.getTracks().forEach(track => track.stop())"];
}

TEST_F(TabCaptureTest, ScreenCapturePermissionPromptIsDismissedOnNavigation)
{
    RetainPtr webView = createWebView(@"<body>Capturing page</body>");
    std::optional<WKDisplayCapturePermissionDecision> promptDecision;
    RetainPtr delegate = showScreenCapturePermissionPrompt(webView, promptDecision);

    [webView synchronouslyLoadHTMLString:@"<body>Another page</body>" baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView window] attachedSheet];
    }));
    EXPECT_EQ(promptDecision, WKDisplayCapturePermissionDecisionDeny);
}

TEST_F(TabCaptureTest, ScreenCapturePermissionPromptIsDismissedOnClose)
{
    RetainPtr webView = createWebView(@"<body>Capturing page</body>");
    std::optional<WKDisplayCapturePermissionDecision> promptDecision;
    RetainPtr delegate = showScreenCapturePermissionPrompt(webView, promptDecision);
    RetainPtr window = [webView window];

    [webView _close];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![window attachedSheet];
    }));
    EXPECT_EQ(promptDecision, WKDisplayCapturePermissionDecisionDeny);
}

TEST_F(TabCaptureTest, ScreenCapturePermissionPromptIsDismissedByPromptFromAnotherPage)
{
    RetainPtr webView1 = createWebView(@"<body>First capturing page</body>");
    std::optional<WKDisplayCapturePermissionDecision> promptDecision1;
    RetainPtr delegate1 = showScreenCapturePermissionPrompt(webView1, promptDecision1);
    RetainPtr window1 = [webView1 window];

    RetainPtr webView2 = createWebView(@"<body>Second capturing page</body>");
    std::optional<WKDisplayCapturePermissionDecision> promptDecision2;
    RetainPtr delegate2 = showScreenCapturePermissionPrompt(webView2, promptDecision2);
    RetainPtr window2 = [webView2 window];
    EXPECT_NE(window1.get(), window2.get());

    EXPECT_TRUE(Util::waitFor([&] {
        return ![window1 attachedSheet];
    }));
    EXPECT_EQ(promptDecision1, WKDisplayCapturePermissionDecisionDeny);
    EXPECT_FALSE(promptDecision2.has_value());
    EXPECT_NOT_NULL([window2 attachedSheet]);

    [webView2 _close];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![window2 attachedSheet];
    }));
    EXPECT_EQ(promptDecision2, WKDisplayCapturePermissionDecisionDeny);
}

TEST_F(TabCaptureTest, CapturedTabStaysVisibleInHiddenWindow)
{
    RetainPtr webView = createCapturingWebView();
    startCapture(webView);

    [m_capturedWebView setVisibility:NO];
    TestWebKitAPI::Util::runFor(0.01_s);
    EXPECT_WK_STREQ(@"visible", visibilityState(m_capturedWebView));

    [webView stringByEvaluatingJavaScript:@"window.stream.getTracks().forEach(track => track.stop())"];
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"hidden"));
}

TEST_F(TabCaptureTest, CapturedTabBackToHiddenWhenNoLongerCaptured)
{
    RetainPtr webView = createCapturingWebView();
    startCapture(webView);

    [m_capturedWebView setVisibility:NO];
    TestWebKitAPI::Util::runFor(0.01_s);
    EXPECT_WK_STREQ(@"visible", visibilityState(m_capturedWebView));

    [webView _setTabPickedForGetDisplayMediaForTesting:webView];
    startSecondCapture(webView);

    // We stop capturing m_capturedWebView while capturing webView. We expect m_capturedWebView to be hidden.
    [webView stringByEvaluatingJavaScript:@"window.stream.getTracks().forEach(track => track.stop())"];
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"hidden"));
}

TEST_F(TabCaptureTest, MutedCaptureLetsTabBeHidden)
{
    RetainPtr webView = createCapturingWebView();
    startCapture(webView);

    [m_capturedWebView setVisibility:NO];
    TestWebKitAPI::Util::runFor(0.01_s);
    EXPECT_WK_STREQ(@"visible", visibilityState(m_capturedWebView));

    setDisplayCaptureState(webView, WKDisplayCaptureStateMuted);
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"hidden"));

    setDisplayCaptureState(webView, WKDisplayCaptureStateActive);
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"visible"));
}

TEST_F(TabCaptureTest, TabStaysVisibleWhileOneOfItsCapturesIsUnmuted)
{
    RetainPtr firstWebView = createCapturingWebView();
    RetainPtr secondWebView = createCapturingWebView();
    startCapture(firstWebView);
    startCapture(secondWebView);

    [m_capturedWebView setVisibility:NO];
    TestWebKitAPI::Util::runFor(0.01_s);
    EXPECT_WK_STREQ(@"visible", visibilityState(m_capturedWebView));

    // The captured tab keeps rendering for the capture of the second page.
    setDisplayCaptureState(firstWebView, WKDisplayCaptureStateMuted);
    EXPECT_TRUE(waitForVideoTrackMuted(firstWebView));
    TestWebKitAPI::Util::runFor(0.01_s);
    EXPECT_WK_STREQ(@"visible", visibilityState(m_capturedWebView));

    // The captured tab no longer need to keep rendering if the second page goes muted.
    setDisplayCaptureState(secondWebView, WKDisplayCaptureStateMuted);
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"hidden"));

    // The captured tab needs to restart rendering if one of the capturing page gets unmuted.
    setDisplayCaptureState(firstWebView, WKDisplayCaptureStateActive);
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"visible"));
}

TEST_F(TabCaptureTest, NewCaptureOfMutedTab)
{
    RetainPtr firstWebView = createCapturingWebView();
    RetainPtr secondWebView = createCapturingWebView();
    startCapture(firstWebView);

    [m_capturedWebView setVisibility:NO];
    setDisplayCaptureState(firstWebView, WKDisplayCaptureStateMuted);
    EXPECT_TRUE(waitForVideoTrackMuted(firstWebView));
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"hidden"));

    // A new capture of the same tab makes it visible again, without unmuting the first capture.
    startCapture(secondWebView);
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"visible"));

    EXPECT_WK_STREQ(@"muted", videoTrackProperty(firstWebView, @"muted ? 'muted' : 'unmuted'"));
    EXPECT_WK_STREQ(@"live", videoTrackProperty(secondWebView, @"readyState"));
    EXPECT_WK_STREQ(@"unmuted", videoTrackProperty(secondWebView, @"muted ? 'muted' : 'unmuted'"));
    EXPECT_EQ([firstWebView _displayCaptureState], WKDisplayCaptureStateMuted);
    EXPECT_EQ([secondWebView _displayCaptureState], WKDisplayCaptureStateActive);

    // Muting the second capture lets the tab be hidden again.
    setDisplayCaptureState(secondWebView, WKDisplayCaptureStateMuted);
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"hidden"));
}

TEST_F(TabCaptureTest, EndCaptureWhileMuted)
{
    RetainPtr firstWebView = createCapturingWebView();
    RetainPtr secondWebView = createCapturingWebView();
    startCapture(firstWebView);
    startCapture(secondWebView);

    [m_capturedWebView setVisibility:NO];
    TestWebKitAPI::Util::runFor(0.01_s);
    EXPECT_WK_STREQ(@"visible", visibilityState(m_capturedWebView));

    setDisplayCaptureState(firstWebView, WKDisplayCaptureStateMuted);
    EXPECT_TRUE(waitForVideoTrackMuted(firstWebView));

    // Ending the muted capture must not count it as muted anymore, the second page still captures the tab.
    [firstWebView stringByEvaluatingJavaScript:@"window.stream.getTracks().forEach(track => track.stop())"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [firstWebView _displayCaptureState] == WKDisplayCaptureStateNone;
    }));
    TestWebKitAPI::Util::runFor(0.1_s);
    EXPECT_WK_STREQ(@"visible", visibilityState(m_capturedWebView));

    setDisplayCaptureState(secondWebView, WKDisplayCaptureStateMuted);
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"hidden"));

    setDisplayCaptureState(secondWebView, WKDisplayCaptureStateActive);
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"visible"));

    // Ending the last capture while muted lets the tab be hidden, and a new capture keeps it visible again.
    setDisplayCaptureState(secondWebView, WKDisplayCaptureStateMuted);
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"hidden"));
    [secondWebView stringByEvaluatingJavaScript:@"window.stream.getTracks().forEach(track => track.stop())"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [secondWebView _displayCaptureState] == WKDisplayCaptureStateNone;
    }));

    startCapture(firstWebView);
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"visible"));
}

TEST_F(TabCaptureTest, CaptureEndsWhenGPUProcessExits)
{
    RetainPtr webView = createCapturingWebView();
    startCapture(webView);

    [m_capturedWebView setVisibility:NO];
    TestWebKitAPI::Util::runFor(0.01_s);
    EXPECT_WK_STREQ(@"visible", visibilityState(m_capturedWebView));

    pid_t gpuProcessIdentifier = [[webView configuration].processPool _gpuProcessIdentifier];
    ASSERT_NE(gpuProcessIdentifier, 0);
    kill(gpuProcessIdentifier, SIGKILL);

    // The tab capture goes away with the GPU process, so the captured tab no longer needs to stay visible.
    EXPECT_TRUE(Util::waitFor([&] {
        return [videoTrackProperty(webView, @"readyState") isEqualToString:@"ended"];
    }));
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"hidden"));
}

TEST_F(TabCaptureTest, CapturedTabKeepsBeingCapturedAfterProcessSwap)
{
    HTTPServer server({
        { "/first"_s, { "<div style='width: 100px; height: 100px; background: red; will-change: transform'></div>"_s } },
        { "/second"_s, { "<div style='width: 137px; height: 59px; background: blue; will-change: transform'></div>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    m_capturedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 300) configuration:server.httpsProxyConfiguration() addToWindow:YES]);
    [m_capturedWebView setNavigationDelegate:navigationDelegate.get()];
    [m_capturedWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/first"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr webView = createCapturingWebView();
    startCapture(webView);
    startCountingFrames(webView);
    EXPECT_TRUE(waitForNewFrames(webView));

    // Only the tab capture keeps the captured tab visible.
    [m_capturedWebView setVisibility:NO];
    auto processIdentifierBeforeNavigation = [m_capturedWebView _webProcessIdentifier];

    [m_capturedWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/second"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE(processIdentifierBeforeNavigation, [m_capturedWebView _webProcessIdentifier]);

    // The tab capture window mirrors the layer tree of the new process.
    EXPECT_TRUE(Util::waitFor([&] {
        [m_capturedWebView waitForNextPresentationUpdate];
        RetainPtr layer = tabCaptureWindowLayer();
        return layer && [[m_capturedWebView _caLayerTreeAsTextForLayer:layer.get() options:_WKCALayerTreeAsTextOptionsRemoteLayersOnly] containsString:@"width: 137 height: 59"];
    }));

    EXPECT_TRUE(waitForNewFrames(webView));
    EXPECT_WK_STREQ(@"live", videoTrackProperty(webView, @"readyState"));
    EXPECT_WK_STREQ(@"visible", visibilityState(m_capturedWebView));

    [webView stringByEvaluatingJavaScript:@"window.stream.getTracks().forEach(track => track.stop())"];
    EXPECT_TRUE(waitForVisibilityState(m_capturedWebView, @"hidden"));
}

// The mock tab is 1280x600 pixels, see MockRealtimeMediaSourceCenter TAB-1.
TEST_F(TabCaptureTest, CapturesAtNativeSize)
{
    RetainPtr webView = createCapturingWebView();
    startCapture(webView);

    EXPECT_WK_STREQ(@"1280x600", videoTrackSettingsSize(webView));
    EXPECT_WK_STREQ(@"1280x600", videoTrackCapabilitiesMaximumSize(webView));

    startCountingFrames(webView);
    EXPECT_TRUE(waitForNewFrames(webView));
    EXPECT_WK_STREQ(@"1280x600", videoFrameSize(webView));
    EXPECT_WK_STREQ(@"1280x600", videoTrackSettingsSize(webView));
}

TEST_F(TabCaptureTest, CapturesAtNativeSizeAfterResize)
{
    RetainPtr webView = createCapturingWebView();
    startCapture(webView);
    startCountingFrames(webView);
    EXPECT_TRUE(waitForNewFrames(webView));
    EXPECT_WK_STREQ(@"1280x600", videoFrameSize(webView));

    // The mock content gets 1.5 times bigger.
    resizeCapturedContent(webView);
    EXPECT_TRUE(Util::waitFor([&] {
        return [videoFrameSize(webView) isEqualToString:@"1920x900"];
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return [videoTrackSettingsSize(webView) isEqualToString:@"1920x900"];
    }));
}

TEST_F(TabCaptureTest, ShowsCursorWhenCapturedTabWindowIsKey)
{
    __block NSPoint mouseLocationInWindow = NSZeroPoint;
    InstanceMethodSwizzler mouseLocationSwizzler {
        NSWindow.class,
        @selector(mouseLocationOutsideOfEventStream),
        imp_implementationWithBlock(^NSPoint(id) { return mouseLocationInWindow; })
    };

    RetainPtr webView = createCapturingWebView();
    startCapture(webView);

    auto moveMouse = ^(NSPoint pointInWindow) {
        mouseLocationInWindow = pointInWindow;
        [m_capturedWebView mouseMoveToPoint:pointInWindow withFlags:0];
    };
    auto waitForCursorVisibility = [&](bool shouldBeVisible) {
        return Util::waitFor([&] {
            return !![m_capturedWebView _tabCaptureCursorLocationForTesting] == shouldBeVisible;
        });
    };
    auto cursorLocation = [&] {
        return [[m_capturedWebView _tabCaptureCursorLocationForTesting] pointValue];
    };

    RetainPtr window = [m_capturedWebView window];
    [window makeKeyWindow];
    [m_capturedWebView waitUntilActivityStateUpdateDone];

    // The web view is 400x300 at the origin of its window, so (100, 200) in window coordinates is (100, 100) in web view coordinates.
    moveMouse(NSMakePoint(100, 200));
    EXPECT_TRUE(waitForCursorVisibility(true));
    EXPECT_TRUE(NSEqualPoints(cursorLocation(), NSMakePoint(100, 100)));

    // The cursor is hidden when the mouse is outside of the web view.
    moveMouse(NSMakePoint(500, 200));
    EXPECT_TRUE(waitForCursorVisibility(false));

    moveMouse(NSMakePoint(200, 100));
    EXPECT_TRUE(waitForCursorVisibility(true));
    EXPECT_TRUE(NSEqualPoints(cursorLocation(), NSMakePoint(200, 200)));

    // The cursor is hidden when the window of the captured tab is no longer the key window.
    [window resignKeyWindow];
    [[NSNotificationCenter defaultCenter] postNotificationName:NSWindowDidResignKeyNotification object:window];
    EXPECT_TRUE(waitForCursorVisibility(false));

    // Mouse moves do not show the cursor while the window is not the key window.
    moveMouse(NSMakePoint(150, 150));
    Util::runFor(0.1_s);
    EXPECT_NULL([m_capturedWebView _tabCaptureCursorLocationForTesting]);

    [window makeKeyWindow];
    EXPECT_TRUE(waitForCursorVisibility(true));
    EXPECT_TRUE(NSEqualPoints(cursorLocation(), NSMakePoint(150, 150)));
}

} // namespace TestWebKitAPI

#endif // ENABLE(MEDIA_STREAM) && HAVE(WINDOW_CAPTURE)
