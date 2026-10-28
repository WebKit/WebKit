/*
 * Copyright (C) 2014-2017 Apple Inc. All rights reserved.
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
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKPreferences.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebView.h>
#import <WebKit/WKWebViewConfiguration.h>
#import <WebKit/WKWebViewPrivate.h>
#import <wtf/RetainPtr.h>
#import <wtf/darwin/DispatchExtras.h>

@class ModalAlertsUIDelegate;

static RetainPtr<TestWKWebView> modalAlertsOpenedWebView;
static RetainPtr<ModalAlertsUIDelegate> modalAlertsUIDelegate;

static unsigned dialogsSeen;

// FIXME: Remove this guard once we fix <https://bugs.webkit.org/show_bug.cgi?id=172614>.
#if PLATFORM(MAC)
static const unsigned dialogsExpected = 4;
static const unsigned dialogsBeforeUnloadConfirmPanel = dialogsExpected - 1;
#else
static const unsigned dialogsExpected = 3;
#endif

static void sawDialog(bool& isDone)
{
    ++dialogsSeen;

    // FIXME: Remove this guard once we fix <https://bugs.webkit.org/show_bug.cgi?id=172614>.
#if PLATFORM(MAC)
    if (dialogsSeen == dialogsBeforeUnloadConfirmPanel) {
        [modalAlertsOpenedWebView sendClicksAtPoint:NSMakePoint(5, 5) numberOfClicks:1];
        [modalAlertsOpenedWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"data:text/html"]]];
        return;
    }
#endif

    if (dialogsSeen == dialogsExpected)
        isDone = true;
}

@interface ModalAlertsUIDelegate : NSObject <WKUIDelegate>
@end

@implementation ModalAlertsUIDelegate {
@package
    bool _isDone;
}

- (WKWebView *)webView:(WKWebView *)webView createWebViewWithConfiguration:(WKWebViewConfiguration *)configuration forNavigationAction:(WKNavigationAction *)navigationAction windowFeatures:(WKWindowFeatures *)windowFeatures
{
    modalAlertsOpenedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    [modalAlertsOpenedWebView setUIDelegate:modalAlertsUIDelegate.get()];
    return modalAlertsOpenedWebView.get();
}

- (void)webView:(WKWebView *)webView runJavaScriptAlertPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(void))completionHandler
{
    EXPECT_STREQ([[[[frame request] URL] absoluteString] UTF8String], "about:blank");
    EXPECT_STREQ([[[frame securityOrigin] protocol] UTF8String], "file");
    EXPECT_STREQ([[[frame securityOrigin] host] UTF8String], "");
    EXPECT_EQ([[frame securityOrigin] port], 0);

    completionHandler();
    sawDialog(_isDone);
}

- (void)webView:(WKWebView *)webView runJavaScriptConfirmPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(BOOL result))completionHandler
{
    EXPECT_STREQ([[[[frame request] URL] absoluteString] UTF8String], "about:blank");
    EXPECT_STREQ([[[frame securityOrigin] protocol] UTF8String], "file");
    EXPECT_STREQ([[[frame securityOrigin] host] UTF8String], "");
    EXPECT_EQ([[frame securityOrigin] port], 0);

    completionHandler(YES);
    sawDialog(_isDone);
}

- (void)webView:(WKWebView *)webView runJavaScriptTextInputPanelWithPrompt:(NSString *)prompt defaultText:(NSString *)defaultText initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(NSString *result))completionHandler
{
    EXPECT_STREQ([[[[frame request] URL] absoluteString] UTF8String], "about:blank");
    EXPECT_STREQ([[[frame securityOrigin] protocol] UTF8String], "file");
    EXPECT_STREQ([[[frame securityOrigin] host] UTF8String], "");
    EXPECT_EQ([[frame securityOrigin] port], 0);

    completionHandler(@"");
    sawDialog(_isDone);
}

// FIXME: Remove this guard once we fix <https://bugs.webkit.org/show_bug.cgi?id=172614>.
#if PLATFORM(MAC)
- (void)_webView:(WKWebView *)webView runBeforeUnloadConfirmPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(BOOL result))completionHandler
{
    EXPECT_STREQ([[[[frame request] URL] absoluteString] UTF8String], "about:blank");
    EXPECT_STREQ([[[frame securityOrigin] protocol] UTF8String], "file");
    EXPECT_STREQ([[[frame securityOrigin] host] UTF8String], "");
    EXPECT_EQ([[frame securityOrigin] port], 0);

    completionHandler(NO);
    sawDialog(_isDone);
}
#endif

@end

TEST(WebKit, ModalAlerts)
{
    dialogsSeen = 0;

    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);

    modalAlertsUIDelegate = adoptNS([[ModalAlertsUIDelegate alloc] init]);
    [webView setUIDelegate:modalAlertsUIDelegate.get()];

    [webView configuration].preferences.javaScriptCanOpenWindowsAutomatically = YES;

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"modal-alerts-in-new-about-blank-window" withExtension:@"html"]];
    [webView loadRequest:request];

    TestWebKitAPI::Util::run(&modalAlertsUIDelegate->_isDone);
}

#if PLATFORM(MAC)

static bool shouldRejectClosingViaPrompt = false;
static bool didRespondToPrompt = false;

@interface SlowBeforeUnloadPromptUIDelegate : NSObject <WKUIDelegate>
@end

@implementation SlowBeforeUnloadPromptUIDelegate

- (void)_webView:(WKWebView *)webView runBeforeUnloadConfirmPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(BOOL result))completionHandler
{
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.5 * NSEC_PER_SEC), mainDispatchQueueSingleton(), ^{
        completionHandler(shouldRejectClosingViaPrompt ? NO : YES);
        didRespondToPrompt = true;
    });
}

- (void)webViewDidClose:(WKWebView *)webView
{
    [webView _close];
}

@end

TEST(WebKit, SlowBeforeUnloadPromptReject)
{
    RetainPtr slowBeforeUnloadPromptUIDelegate = adoptNS([[SlowBeforeUnloadPromptUIDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    [webView setUIDelegate:slowBeforeUnloadPromptUIDelegate.get()];
    [webView synchronouslyLoadTestPageNamed:@"beforeunload"];
    [webView waitForNextPresentationUpdate];

    // Need a user gesture on the page before being allowed to show the beforeunload prompt.
    [webView sendClicksAtPoint:NSMakePoint(50, 50) numberOfClicks:1];
    [webView waitForPendingMouseEvents];

    shouldRejectClosingViaPrompt = true;
    didRespondToPrompt = false;
    [webView _tryClose];

    TestWebKitAPI::Util::run(&didRespondToPrompt);
    EXPECT_FALSE([webView _isClosed]);

    TestWebKitAPI::Util::runFor(0.1_s);
    EXPECT_FALSE([webView _isClosed]);
}

TEST(WebKit, SlowBeforeUnloadPromptAllow)
{
    RetainPtr slowBeforeUnloadPromptUIDelegate = adoptNS([[SlowBeforeUnloadPromptUIDelegate alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    [webView setUIDelegate:slowBeforeUnloadPromptUIDelegate.get()];
    [webView synchronouslyLoadTestPageNamed:@"beforeunload"];
    [webView waitForNextPresentationUpdate];

    // Need a user gesture on the page before being allowed to show the beforeunload prompt.
    [webView sendClicksAtPoint:NSMakePoint(50, 50) numberOfClicks:1];
    [webView waitForPendingMouseEvents];

    shouldRejectClosingViaPrompt = false;
    didRespondToPrompt = false;
    [webView _tryClose];

    TestWebKitAPI::Util::run(&didRespondToPrompt);

    while (![webView _isClosed])
        TestWebKitAPI::Util::runFor(0.1_s);
}

TEST(WebKit, BeforeUnloadPromptRejectOnReload)
{
    RetainPtr slowBeforeUnloadPromptUIDelegate = adoptNS([[SlowBeforeUnloadPromptUIDelegate alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView setUIDelegate:slowBeforeUnloadPromptUIDelegate.get()];
    [webView synchronouslyLoadTestPageNamed:@"beforeunload"];

    TestWebKitAPI::Util::spinRunLoop(10);

    // Need a user gesture on the page before being allowed to show the beforeunload prompt.
    [webView sendClicksAtPoint:NSMakePoint(5, 5) numberOfClicks:1];

    TestWebKitAPI::Util::spinRunLoop(10);

    shouldRejectClosingViaPrompt = true;
    didRespondToPrompt = false;
    [webView reload];

    TestWebKitAPI::Util::run(&didRespondToPrompt);

    EXPECT_FALSE([webView _isClosed]);

    TestWebKitAPI::Util::runFor(0.1_s);
    EXPECT_FALSE([webView _isClosed]);
}

TEST(WebKit, BeforeUnloadPromptAllowOnReload)
{
    RetainPtr slowBeforeUnloadPromptUIDelegate = adoptNS([[SlowBeforeUnloadPromptUIDelegate alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView setUIDelegate:slowBeforeUnloadPromptUIDelegate.get()];
    [webView synchronouslyLoadTestPageNamed:@"beforeunload"];

    TestWebKitAPI::Util::spinRunLoop(10);

    // Need a user gesture on the page before being allowed to show the beforeunload prompt.
    [webView sendClicksAtPoint:NSMakePoint(5, 5) numberOfClicks:1];

    TestWebKitAPI::Util::spinRunLoop(10);

    shouldRejectClosingViaPrompt = false;
    didRespondToPrompt = false;
    [webView reload];

    TestWebKitAPI::Util::run(&didRespondToPrompt);

    EXPECT_FALSE([webView _isClosed]);

    TestWebKitAPI::Util::runFor(0.1_s);
    EXPECT_FALSE([webView _isClosed]);
}

static bool webViewDidCloseCalled = false;
static unsigned viewDidCloseCallCount = 0;

@interface SlowBeforeUnloadHandlerUIDelegate : NSObject <WKUIDelegate>
@end

@implementation SlowBeforeUnloadHandlerUIDelegate

- (void)_webView:(WKWebView *)webView runBeforeUnloadConfirmPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(BOOL result))completionHandler
{
    completionHandler(YES);
}

- (void)webViewDidClose:(WKWebView *)webView
{
    ++viewDidCloseCallCount;
    webViewDidCloseCalled = true;
}

@end

TEST(WebKit, SlowBeforeUnloadHandlerSingleClosePageCall)
{
    webViewDidCloseCalled = false;
    viewDidCloseCallCount = 0;

    RetainPtr slowBeforeUnloadHandlerUIDelegate = adoptNS([[SlowBeforeUnloadHandlerUIDelegate alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView setUIDelegate:slowBeforeUnloadHandlerUIDelegate.get()];
    [webView synchronouslyLoadTestPageNamed:@"beforeunload-slow"];

    TestWebKitAPI::Util::spinRunLoop(10);

    // Need a user gesture on the page before being allowed to show the beforeunload prompt.
    [webView sendClicksAtPoint:NSMakePoint(5, 5) numberOfClicks:1];

    TestWebKitAPI::Util::spinRunLoop(100);

    [webView _tryClose];

    TestWebKitAPI::Util::run(&webViewDidCloseCalled);
    EXPECT_EQ(1U, viewDidCloseCallCount);
    EXPECT_FALSE([webView _isClosed]);

    TestWebKitAPI::Util::runFor(0.2_s);

    EXPECT_EQ(1U, viewDidCloseCallCount);
    EXPECT_FALSE([webView _isClosed]);
}

#endif

@interface BeforeUnloadConfirmPanelUIDelegate : NSObject <WKUIDelegate>
@property (nonatomic) BOOL shouldLeave;
@property (nonatomic, readonly) NSUInteger callCount;
@property (nonatomic, readonly) NSString *message;
@property (nonatomic, readonly) WKFrameInfo *frame;
@end

@implementation BeforeUnloadConfirmPanelUIDelegate {
    RetainPtr<NSString> _message;
    RetainPtr<WKFrameInfo> _frame;
}

- (NSString *)message
{
    return _message.get();
}

- (WKFrameInfo *)frame
{
    return _frame.get();
}

- (void)webView:(WKWebView *)webView runBeforeUnloadConfirmPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(WKBeforeUnloadConfirmResult result))completionHandler
{
    ++_callCount;
    _message = message;
    _frame = frame;
    completionHandler(_shouldLeave ? WKBeforeUnloadConfirmResultLeave : WKBeforeUnloadConfirmResultStay);
}

@end

@interface BeforeUnloadConfirmPanelAPIAndSPIUIDelegate : BeforeUnloadConfirmPanelUIDelegate
@property (nonatomic, readonly) NSUInteger spiCallCount;
@end

@implementation BeforeUnloadConfirmPanelAPIAndSPIUIDelegate

- (void)_webView:(WKWebView *)webView runBeforeUnloadConfirmPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(BOOL result))completionHandler
{
    ++_spiCallCount;
    completionHandler(self.shouldLeave);
}

@end

static RetainPtr<TestWKWebView> webViewWithBeforeUnloadPage(id<WKUIDelegate> delegate)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600)]);
    [webView setUIDelegate:delegate];
    [webView synchronouslyLoadTestPageNamed:@"beforeunload"];
    return webView;
}

// The page can only ask for confirmation if the user has interacted with it. Script the app evaluates runs as a user
// gesture, so navigate from inside it.
static void navigateAwayWithUserGesture(TestWKWebView *webView)
{
    [webView evaluateJavaScript:@"location.href = 'about:blank'" completionHandler:nil];
}

TEST(WebKit, BeforeUnloadConfirmPanelAPIStay)
{
    RetainPtr delegate = adoptNS([[BeforeUnloadConfirmPanelUIDelegate alloc] init]);
    RetainPtr webView = webViewWithBeforeUnloadPage(delegate.get());
    RetainPtr<NSURL> originalURL = [webView URL];

    delegate.get().shouldLeave = NO;
    navigateAwayWithUserGesture(webView.get());

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return delegate.get().callCount > 0;
    })) << "The page didn't ask for confirmation before navigating away";
    EXPECT_WK_STREQ(@"foo", delegate.get().message);
    EXPECT_TRUE(delegate.get().frame.isMainFrame);

    TestWebKitAPI::Util::runFor(0.1_s);
    EXPECT_WK_STREQ([originalURL absoluteString], [webView URL].absoluteString);
    EXPECT_EQ(1U, delegate.get().callCount);
}

TEST(WebKit, BeforeUnloadConfirmPanelAPILeave)
{
    RetainPtr delegate = adoptNS([[BeforeUnloadConfirmPanelUIDelegate alloc] init]);
    RetainPtr webView = webViewWithBeforeUnloadPage(delegate.get());

    delegate.get().shouldLeave = YES;
    navigateAwayWithUserGesture(webView.get());

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [[webView URL].absoluteString isEqualToString:@"about:blank"];
    })) << "The page didn't navigate away";
    EXPECT_EQ(1U, delegate.get().callCount);
    EXPECT_WK_STREQ(@"foo", delegate.get().message);
}

TEST(WebKit, BeforeUnloadConfirmPanelAPIPreferredOverSPI)
{
    RetainPtr delegate = adoptNS([[BeforeUnloadConfirmPanelAPIAndSPIUIDelegate alloc] init]);
    RetainPtr webView = webViewWithBeforeUnloadPage(delegate.get());

    delegate.get().shouldLeave = YES;
    navigateAwayWithUserGesture(webView.get());

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [[webView URL].absoluteString isEqualToString:@"about:blank"];
    })) << "The page didn't navigate away";
    EXPECT_EQ(1U, delegate.get().callCount);
    EXPECT_EQ(0U, delegate.get().spiCallCount);
}
