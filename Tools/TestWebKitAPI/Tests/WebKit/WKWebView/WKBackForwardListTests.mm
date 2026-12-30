/*
 * Copyright (C) 2016 Apple Inc. All rights reserved.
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

#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/SiteIsolationUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import "TestURLSchemeHandler.h"
#import <CommonCrypto/CommonDigest.h>
#import <WebCore/HistoryItem.h>
#import <WebKit/WKArray.h>
#import <WebKit/WKBackForwardListItemPrivate.h>
#import <WebKit/WKBackForwardListPrivate.h>
#import <WebKit/WKBackForwardListRef.h>
#import <WebKit/WKNavigationDelegatePrivate.h>
#import <WebKit/WKNavigationPrivate.h>
#import <WebKit/WKPagePrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKRetainPtr.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKSessionState.h>
#import <wtf/RetainPtr.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/StringBuilder.h>
#import <wtf/text/WTFString.h>

static NSString *loadableURL1 = @"data:text/html,no%20error%20A";
static NSString *loadableURL2 = @"data:text/html,no%20error%20B";
static NSString *loadableURL3 = @"data:text/html,no%20error%20C";

TEST(WKBackForwardList, RemoveCurrentItem)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL3]]];
    [webView _test_waitForDidFinishNavigation];

    WKBackForwardList *list = [webView backForwardList];
    EXPECT_EQ((NSUInteger)2, list.backList.count);
    EXPECT_EQ((NSUInteger)0, list.forwardList.count);
    EXPECT_STREQ([[list.currentItem URL] absoluteString].UTF8String, loadableURL3.UTF8String);

    _WKSessionState *sessionState = [webView _sessionStateWithFilter:^BOOL(WKBackForwardListItem *item)
    {
        return [item.URL isEqual:[NSURL URLWithString:loadableURL2]];
    }];

    [webView _restoreSessionState:sessionState andNavigate:NO];

    WKBackForwardList *newList = [webView backForwardList];

    EXPECT_EQ((NSUInteger)0, newList.backList.count);
    EXPECT_EQ((NSUInteger)0, newList.forwardList.count);
    EXPECT_STREQ([[newList.currentItem URL] absoluteString].UTF8String, loadableURL2.UTF8String);
}

TEST(WKBackForwardList, RemoveCurrentItemWithNeighbors)
{
    // Regression test: when the current item is filtered out, the currentIndex should
    // be decremented (so the predecessor becomes current), not left unchanged (which
    // would make the successor current).
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL3]]];
    [webView _test_waitForDidFinishNavigation];

    [webView goBack];
    [webView _test_waitForDidFinishNavigation];

    // entries = [A, B(current), C], currentIndex = 1
    WKBackForwardList *list = [webView backForwardList];
    EXPECT_EQ((NSUInteger)1, list.backList.count);
    EXPECT_EQ((NSUInteger)1, list.forwardList.count);
    EXPECT_STREQ([[list.currentItem URL] absoluteString].UTF8String, loadableURL2.UTF8String);

    // Filter out B (the current item), keeping A and C.
    _WKSessionState *sessionState = [webView _sessionStateWithFilter:^BOOL(WKBackForwardListItem *item) {
        return ![item.URL isEqual:[NSURL URLWithString:loadableURL2]];
    }];

    [webView _restoreSessionState:sessionState andNavigate:NO];

    // Restored list should be [A, C] with A as current (predecessor), not C (successor).
    WKBackForwardList *newList = [webView backForwardList];
    EXPECT_EQ((NSUInteger)0, newList.backList.count);
    EXPECT_EQ((NSUInteger)1, newList.forwardList.count);
    EXPECT_STREQ([[newList.currentItem URL] absoluteString].UTF8String, loadableURL1.UTF8String);
}

TEST(WKBackForwardList, CanNotGoBackAfterRestoringEmptySessionState)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    [webView _test_waitForDidFinishNavigation];

    WKBackForwardList *list = [webView backForwardList];
    EXPECT_EQ(YES, [webView canGoBack]);
    EXPECT_EQ(NO, [webView canGoForward]);
    EXPECT_EQ((NSUInteger)1, list.backList.count);
    EXPECT_EQ((NSUInteger)0, list.forwardList.count);

    RetainPtr singlePageWebView = adoptNS([[WKWebView alloc] init]);

    [singlePageWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [singlePageWebView _test_waitForDidFinishNavigation];

    [webView _restoreSessionState:[singlePageWebView _sessionState] andNavigate:NO];

    WKBackForwardList *newList = [webView backForwardList];

    EXPECT_EQ(NO, [webView canGoBack]);
    EXPECT_EQ(NO, [webView canGoForward]);
    EXPECT_EQ((NSUInteger)0, newList.backList.count);
    EXPECT_EQ((NSUInteger)0, newList.forwardList.count);
}

TEST(WKBackForwardList, RestoringNilSessionState)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    [webView _test_waitForDidFinishNavigation];

    WKBackForwardList *list = [webView backForwardList];
    EXPECT_EQ(YES, [webView canGoBack]);
    EXPECT_EQ(NO, [webView canGoForward]);
    EXPECT_EQ((NSUInteger)1, list.backList.count);
    EXPECT_EQ((NSUInteger)0, list.forwardList.count);

    RetainPtr singlePageWebView = adoptNS([[WKWebView alloc] init]);

    [singlePageWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [singlePageWebView _test_waitForDidFinishNavigation];

    [webView _restoreSessionState:nil andNavigate:NO];

    WKBackForwardList *newList = [webView backForwardList];

    EXPECT_EQ(YES, [webView canGoBack]);
    EXPECT_EQ(NO, [webView canGoForward]);
    EXPECT_EQ((NSUInteger)1, newList.backList.count);
    EXPECT_EQ((NSUInteger)0, newList.forwardList.count);
}

static bool done;
static size_t navigations;

@interface AsyncPolicyDecisionDelegate : NSObject <WKNavigationDelegate, WKUIDelegate>
@end

@implementation AsyncPolicyDecisionDelegate

- (void)webView:(WKWebView *)webView didFinishNavigation:(null_unspecified WKNavigation *)navigation
{
    if (navigations++)
        done = true;
}

- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler
{
    dispatch_async(mainDispatchQueueSingleton(), ^{
        decisionHandler(WKNavigationActionPolicyAllow);
    });
}

@end

TEST(WKBackForwardList, WindowLocationAsyncPolicyDecision)
{
    NSURL *simple = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    NSURL *simple2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);
    RetainPtr delegate = adoptNS([[AsyncPolicyDecisionDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];
    [webView loadHTMLString:@"<script>window.location='simple.html'</script>" baseURL:simple2];
    TestWebKitAPI::Util::run(&done);
    EXPECT_STREQ(webView.get().backForwardList.currentItem.URL.absoluteString.UTF8String, simple.absoluteString.UTF8String);
}

TEST(WKBackForwardList, InteractionStateRestoration)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];
    RetainPtr url3 = [NSBundle.test_resourcesBundle URLForResource:@"simple3" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url3.get()]];
    [webView _test_waitForDidFinishNavigation];

    WKBackForwardList *list = [webView backForwardList];
    EXPECT_EQ((NSUInteger)2, list.backList.count);
    EXPECT_EQ((NSUInteger)0, list.forwardList.count);
    EXPECT_STREQ([[list.currentItem URL] absoluteString].UTF8String, [url3 absoluteString].UTF8String);

    id interactionState = [webView interactionState];
    RetainPtr<NSURL> temporaryFile = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:[NSUUID UUID].UUIDString] isDirectory:NO];
    NSError *error = nil;
    RetainPtr<NSData> archivedInteractionState = [NSKeyedArchiver archivedDataWithRootObject:interactionState requiringSecureCoding:YES error:&error];
    EXPECT_TRUE(!error);
    interactionState = nil;
    [archivedInteractionState writeToURL:temporaryFile.get() options:NSDataWritingAtomic error:&error];
    archivedInteractionState = nil;
    EXPECT_TRUE(!error);

    webView = adoptNS([[WKWebView alloc] init]);

    archivedInteractionState = [NSData dataWithContentsOfURL:temporaryFile.get()];
    interactionState = [NSKeyedUnarchiver unarchivedObjectOfClass:[(id)[webView interactionState] class] fromData:archivedInteractionState.get() error:&error];
    EXPECT_TRUE(!error);

    [webView setInteractionState:interactionState];
    [webView _test_waitForDidFinishNavigation];

    WKBackForwardList *newList = [webView backForwardList];

    EXPECT_EQ((NSUInteger)2, newList.backList.count);
    EXPECT_EQ((NSUInteger)0, newList.forwardList.count);
    EXPECT_STREQ([[newList.currentItem URL] absoluteString].UTF8String, [url3 absoluteString].UTF8String);

    done = false;
    [webView evaluateJavaScript:@"document.body.innerText" completionHandler:^(id result, NSError *error) {
        EXPECT_TRUE(!error);
        NSString* bodyText = result;
        EXPECT_WK_STREQ(@"Third simple HTML file.", bodyText);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    [webView goBack];
    [webView _test_waitForDidFinishNavigation];

    done = false;
    [webView evaluateJavaScript:@"document.body.innerText" completionHandler:^(id result, NSError *error) {
        EXPECT_TRUE(!error);
        NSString* bodyText = result;
        EXPECT_WK_STREQ(@"Second simple HTML file.", bodyText);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    [webView goBack];
    [webView _test_waitForDidFinishNavigation];

    done = false;
    [webView evaluateJavaScript:@"document.body.innerText" completionHandler:^(id result, NSError *error) {
        EXPECT_TRUE(!error);
        NSString* bodyText = result;
        EXPECT_WK_STREQ(@"Simple HTML file.", bodyText);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(WKBackForwardList, InteractionStateRestorationNil)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];
    RetainPtr url3 = [NSBundle.test_resourcesBundle URLForResource:@"simple3" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url3.get()]];
    [webView _test_waitForDidFinishNavigation];

    WKBackForwardList *list = [webView backForwardList];
    EXPECT_EQ((NSUInteger)2, list.backList.count);
    EXPECT_EQ((NSUInteger)0, list.forwardList.count);
    EXPECT_STREQ([[list.currentItem URL] absoluteString].UTF8String, [url3 absoluteString].UTF8String);

    [webView setInteractionState:nil];

    list = [webView backForwardList];
    EXPECT_EQ((NSUInteger)2, list.backList.count);
    EXPECT_EQ((NSUInteger)0, list.forwardList.count);
    EXPECT_STREQ([[list.currentItem URL] absoluteString].UTF8String, [url3 absoluteString].UTF8String);
}

TEST(WKBackForwardList, InteractionStateRestorationInvalid)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];
    RetainPtr url3 = [NSBundle.test_resourcesBundle URLForResource:@"simple3" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url3.get()]];
    [webView _test_waitForDidFinishNavigation];

    WKBackForwardList *list = [webView backForwardList];
    EXPECT_EQ((NSUInteger)2, list.backList.count);
    EXPECT_EQ((NSUInteger)0, list.forwardList.count);
    EXPECT_STREQ([[list.currentItem URL] absoluteString].UTF8String, [url3 absoluteString].UTF8String);

    NSString *invalidState = @"foo";
    [webView setInteractionState:invalidState];

    list = [webView backForwardList];
    EXPECT_EQ((NSUInteger)2, list.backList.count);
    EXPECT_EQ((NSUInteger)0, list.forwardList.count);
    EXPECT_STREQ([[list.currentItem URL] absoluteString].UTF8String, [url3 absoluteString].UTF8String);
}

// Restoring state with multiple items causes the Swift restoreFromState loop to iterate more than
// once, which can trigger an ASAN false positive if Swift reuses a stack slot that C++ poisoned
// via leakRef in the previous iteration.
TEST(WKBackForwardList, InteractionStateRestorationMultipleItems)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [webView _test_waitForDidFinishNavigation];

    id interactionState = [webView interactionState];

    webView = adoptNS([[WKWebView alloc] init]);
    [webView setInteractionState:interactionState];
    [webView _test_waitForDidFinishNavigation];

    RetainPtr list = [webView backForwardList];
    EXPECT_EQ((NSUInteger)1, list.get().backList.count);
    EXPECT_EQ((NSUInteger)0, list.get().forwardList.count);
    EXPECT_STREQ([[list.get().currentItem URL] absoluteString].UTF8String, url2.get().absoluteString.UTF8String);
    EXPECT_STREQ([[list.get().backList.firstObject URL] absoluteString].UTF8String, url1.get().absoluteString.UTF8String);
}

@interface WKBackForwardNavigationDelegate : NSObject <WKNavigationDelegatePrivate>
- (void)waitForDidFinishNavigationOrDidSameDocumentNavigation;
@property (nonatomic, copy) void (^backForwardListItemAdded)(WKBackForwardListItem *);
@end

static RetainPtr<WKNavigation> lastNavigation;

@implementation WKBackForwardNavigationDelegate {
    bool _navigated;
    bool _didFinishNavigation;
}

- (instancetype) init
{
    self = [super init];
    return self;
}

- (void)webView:(WKWebView *)webView didReceiveAuthenticationChallenge:(NSURLAuthenticationChallenge *)challenge completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition disposition, NSURLCredential *credential))completionHandler
{
    EXPECT_WK_STREQ(challenge.protectionSpace.authenticationMethod, NSURLAuthenticationMethodServerTrust);
    completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    _navigated = true;
    _didFinishNavigation = true;
    lastNavigation = navigation;
}

- (void)_webView:(WKWebView *)webView navigation:(WKNavigation *)navigation didSameDocumentNavigation:(_WKSameDocumentNavigationType)navigationType
{
    if (navigationType == _WKSameDocumentNavigationTypeSessionStatePush || navigationType == _WKSameDocumentNavigationTypeSessionStatePop) {
        _navigated = true;
        lastNavigation = navigation;
    }
}

- (void)_webView:(WKWebView *)webView backForwardListItemAdded:(WKBackForwardListItem *)itemAdded removed:(NSArray<WKBackForwardListItem *> *)itemsRemoved
{
    if (_backForwardListItemAdded)
        _backForwardListItemAdded(itemAdded);
}

- (void)waitForDidFinishNavigationOrDidSameDocumentNavigation
{
    _navigated = false;
    TestWebKitAPI::Util::run(&_navigated);
}

- (void)waitForDidFinishNavigation
{
    _didFinishNavigation = false;
    TestWebKitAPI::Util::run(&_didFinishNavigation);
}

@end

TEST(WKBackForwardList, BackSwipeNavigationSkipsItemsWithoutUserGesture)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500)]);
    [webView setAllowsBackForwardNavigationGestures:YES];
    [webView becomeFirstResponder];

    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // Add back/forward list items without user gestures.
    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, document.title, location.pathname + '#a');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, document.title, location.pathname + '#b');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, document.title, location.pathname + '#c');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // 4 items in the back list, but most should be invisible because of the user gesture flag.
    EXPECT_EQ([webView backForwardList].backList.count, 1U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);

    // Navigating back via a swipe gesture should skip those back/forward list items without a user gesture.
    [webView _beginBackSwipeForTesting];
    [webView _completeBackSwipeForTesting];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url1 absoluteString].UTF8String);

    // 4 items in the forward list, but most should be invisible because of the user gesture flag.
    EXPECT_EQ([webView backForwardList].forwardList.count, 1U);
    EXPECT_EQ([webView backForwardList].backList.count, 0U);
}

TEST(WKBackForwardList, BackSwipeNavigationDoesNotSkipItemsWithUserGesture)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500)]);
    [webView setAllowsBackForwardNavigationGestures:YES];
    [webView becomeFirstResponder];

    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // Add back/forward list item with a user gesture.
    [webView evaluateJavaScript:@"history.pushState(null, document.title, location.pathname + '#a');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_EQ([webView backForwardList].backList.count, 2U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);

    // Navigating back via a swipe gesture should skip those back/forward list items without a user gesture.
    [webView _beginBackSwipeForTesting];
    [webView _completeBackSwipeForTesting];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url2 absoluteString].UTF8String);

    EXPECT_EQ([webView backForwardList].backList.count, 1U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 1U);
}

struct SkipItemsBackForwardListFixture {
    RetainPtr<WKWebView> webView;
    RetainPtr<WKBackForwardNavigationDelegate> navigationDelegate;
    RetainPtr<NSURL> url1;
    RetainPtr<NSURL> url2;
    RetainPtr<NSURL> url3;
};

@interface WKWebView (WKBackForwardListTestingPrivate)
- (WKPageRef)_pageForTesting;
@end

static void verifyBackForwardListCountsMatchArraySizes(WKWebView *webView)
{
    WKBackForwardListRef list = WKPageGetBackForwardList([webView _pageForTesting]);

    unsigned forwardCount = WKBackForwardListGetForwardListCount(list);
    auto forwardArray = adoptWK(WKBackForwardListCopyForwardListWithLimit(list, forwardCount));
    EXPECT_EQ(static_cast<size_t>(forwardCount), WKArrayGetSize(forwardArray.get()));

    unsigned backCount = WKBackForwardListGetBackListCount(list);
    auto backArray = adoptWK(WKBackForwardListCopyBackListWithLimit(list, backCount));
    EXPECT_EQ(static_cast<size_t>(backCount), WKArrayGetSize(backArray.get()));
}

// Builds the back/forward list:
// url1 -> url2 -> url2#a (no user gesture) -> url2#b (no user gesture) -> url2#c (no user gesture) -> url3 **
static SkipItemsBackForwardListFixture setupBackForwardListWithItemsWithoutUserGesture(NOESCAPE Function<void(WKWebView *, ASCIILiteral destination)>&& navigate)
{
    static RetainPtr url1 = adoptNS([[NSURL alloc] initWithString:@"test://example/simple.html"]);
    static RetainPtr url2 = adoptNS([[NSURL alloc] initWithString:@"test://example/simple2.html"]);
    static RetainPtr url3 = adoptNS([[NSURL alloc] initWithString:@"test://example/simple3.html"]);

    // Build a single shared WKWebViewConfiguration once: the URL scheme handler (with
    // pre-built per-URL responses), a shared WKProcessPool so WebProcesses get cached
    // across fixtures and --gtest_repeat iterations, and a shared ephemeral
    // WKWebsiteDataStore so cookies/cache stay in memory (avoiding disk I/O entirely).
    static RetainPtr configuration = ([] {
        static constexpr auto htmlBytes = "<html><body>simple</body></html>"_s;
        RetainPtr data = toNSDataNoCopy(htmlBytes.span8(), FreeWhenDone::No);
        auto makeResponse = [&data](NSURL *url) {
            return adoptNS([[NSURLResponse alloc] initWithURL:url MIMEType:@"text/html" expectedContentLength:[data length] textEncodingName:nil]);
        };
        RetainPtr<NSDictionary> responseByURL = adoptNS([[NSDictionary alloc] initWithObjectsAndKeys:
            makeResponse(url1.get()).get(), url1.get(),
            makeResponse(url2.get()).get(), url2.get(),
            makeResponse(url3.get()).get(), url3.get(),
            nil]);

        RetainPtr schemeHandler = adoptNS([[TestURLSchemeHandler alloc] init]);
        [schemeHandler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
            [task didReceiveResponse:[responseByURL objectForKey:[[task request] URL]]];
            [task didReceiveData:data.get()];
            [task didFinish];
        }];

        RetainPtr config = adoptNS([[WKWebViewConfiguration alloc] init]);
        [config setURLSchemeHandler:schemeHandler.get() forURLScheme:@"test"];
        [config setProcessPool:adoptNS([WKProcessPool new]).get()];
        [config setWebsiteDataStore:[WKWebsiteDataStore nonPersistentDataStore]];
        return config;
    }());

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    [webView _launchInitialProcessIfNecessary];
    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // Add back/forward list items without user gestures.
    navigate(webView.get(), "location.pathname + '#a'"_s);
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_FALSE([lastNavigation _isUserInitiated]);
    EXPECT_TRUE(webView.get().backForwardList.currentItem._wasCreatedByJSWithoutUserInteraction);
    RetainPtr expectedURLString = makeString(String([url2 absoluteString]), "#a"_s).createNSString();
    EXPECT_WK_STREQ([lastNavigation _request].URL.absoluteString.UTF8String, expectedURLString.get().UTF8String);

    navigate(webView.get(), "location.pathname + '#b'"_s);
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_FALSE([lastNavigation _isUserInitiated]);
    EXPECT_TRUE(webView.get().backForwardList.currentItem._wasCreatedByJSWithoutUserInteraction);
    expectedURLString = makeString(String([url2 absoluteString]), "#b"_s).createNSString();
    EXPECT_WK_STREQ([lastNavigation _request].URL.absoluteString.UTF8String, expectedURLString.get().UTF8String);

    navigate(webView.get(), "location.pathname + '#c'"_s);
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_FALSE([lastNavigation _isUserInitiated]);
    EXPECT_TRUE(webView.get().backForwardList.currentItem._wasCreatedByJSWithoutUserInteraction);
    expectedURLString = makeString(String([url2 absoluteString]), "#c"_s).createNSString();
    EXPECT_WK_STREQ([lastNavigation _request].URL.absoluteString.UTF8String, expectedURLString.get().UTF8String);

    [webView loadRequest:[NSURLRequest requestWithURL:url3.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_FALSE([webView backForwardList].currentItem._wasCreatedByJSWithoutUserInteraction);

    EXPECT_EQ([webView backForwardList].backList.count, 2U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);
    verifyBackForwardListCountsMatchArraySizes(webView.get());

    SkipItemsBackForwardListFixture fixture;
    fixture.webView = WTF::move(webView);
    fixture.navigationDelegate = WTF::move(navigationDelegate);
    fixture.url1 = url1;
    fixture.url2 = url2;
    fixture.url3 = url3;
    return fixture;
}

// Phase 1 check: idempotent — leaves state unchanged (back to url3, backList=2, forwardList=0).
static void runBackForwardNavigationSkipsItemsWithoutUserGestureCheck(const SkipItemsBackForwardListFixture& fixture)
{
    // We are now on url3. Let's go back.
    [fixture.webView goBack];
    [fixture.navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // url1 -> url2 -> url2#a (no user gesture) -> url2#b (no user gesture) -> url2#c (no user gesture) ** -> url3
    RetainPtr expectedURLString = makeString(String([fixture.url2 absoluteString]), "#c"_s).createNSString();
    EXPECT_STREQ([fixture.webView URL].absoluteString.UTF8String, expectedURLString.get().UTF8String);
    EXPECT_EQ([fixture.webView backForwardList].backList.count, 1U);
    EXPECT_EQ([fixture.webView backForwardList].forwardList.count, 1U);
    verifyBackForwardListCountsMatchArraySizes(fixture.webView.get());

    // Let's go back again.
    [fixture.webView goBack];
    [fixture.navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // We should have skipped over url2#b, url2#a and url2, to end up on url1.
    // url1 ** -> url2 -> url2#a (no user gesture) -> url2#b (no user gesture) -> url2#c (no user gesture) -> url3
    EXPECT_STREQ([fixture.webView URL].absoluteString.UTF8String, [fixture.url1 absoluteString].UTF8String);
    EXPECT_EQ([fixture.webView backForwardList].backList.count, 0U);
    EXPECT_EQ([fixture.webView backForwardList].forwardList.count, 2U);
    verifyBackForwardListCountsMatchArraySizes(fixture.webView.get());

    // Now let's go forward.
    [fixture.webView goForward];
    [fixture.navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // We should get to the latest url2 URL, that is url2#c.
    // url1 -> url2 -> url2#a (no user gesture) -> url2#b (no user gesture) -> url2#c (no user gesture) ** -> url3
    expectedURLString = makeString(String([fixture.url2 absoluteString]), "#c"_s).createNSString();
    EXPECT_STREQ([fixture.webView URL].absoluteString.UTF8String, expectedURLString.get().UTF8String);
    EXPECT_EQ([fixture.webView backForwardList].backList.count, 1U);
    EXPECT_EQ([fixture.webView backForwardList].forwardList.count, 1U);
    verifyBackForwardListCountsMatchArraySizes(fixture.webView.get());

    // Let's go forward again.
    [fixture.webView goForward];
    [fixture.navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // We should now be on url3.
    EXPECT_STREQ([fixture.webView URL].absoluteString.UTF8String, [fixture.url3 absoluteString].UTF8String);

    EXPECT_EQ([fixture.webView backForwardList].backList.count, 2U);
    EXPECT_EQ([fixture.webView backForwardList].forwardList.count, 0U);
    verifyBackForwardListCountsMatchArraySizes(fixture.webView.get());
}

// Phase 2 check: mutating — leaves state on url2#b. Must run after the Phase 1 check.
static void runJSHistoryBackDoesNotSkipItemsWithoutUserGestureCheck(const SkipItemsBackForwardListFixture& fixture)
{
    // Navigating via the JS API shouldn't skip those back/forward list items.
    [fixture.webView _evaluateJavaScriptWithoutUserGesture:@"history.back();" completionHandler:^(id, NSError *) { }];
    [fixture.navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    RetainPtr expectedURLString = makeString(String([fixture.url2 absoluteString]), "#c"_s).createNSString();
    EXPECT_STREQ([fixture.webView URL].absoluteString.UTF8String, expectedURLString.get().UTF8String);
    EXPECT_EQ([fixture.webView backForwardList].backList.count, 1U);
    EXPECT_EQ([fixture.webView backForwardList].forwardList.count, 1U);
    verifyBackForwardListCountsMatchArraySizes(fixture.webView.get());

    [fixture.webView _evaluateJavaScriptWithoutUserGesture:@"history.back();" completionHandler:^(id, NSError *) { }];
    [fixture.navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    expectedURLString = makeString(String([fixture.url2 absoluteString]), "#b"_s).createNSString();
    EXPECT_STREQ([fixture.webView URL].absoluteString.UTF8String, expectedURLString.get().UTF8String);
    EXPECT_EQ([fixture.webView backForwardList].backList.count, 1U);
    EXPECT_EQ([fixture.webView backForwardList].forwardList.count, 1U);
    verifyBackForwardListCountsMatchArraySizes(fixture.webView.get());
}

// Test fixtures: the back/forward list setup is built once per fixture (via SetUpTestSuite)
// and reused across both Phase 1 (skip checks) and Phase 2 (JS history.back checks). Phase 1
// is idempotent, so it must come first; Phase 2 mutates and runs last. Tests within a fixture
// are run in source order.

static void pushStateNavigate(WKWebView *webView, ASCIILiteral destination)
{
    [webView _evaluateJavaScriptWithoutUserGesture:makeString("history.pushState(null, document.title, "_s, destination, ");"_s).createNSString().get() completionHandler:nil];
}

static void fragmentNavigate(WKWebView *webView, ASCIILiteral destination)
{
    [webView _evaluateJavaScriptWithoutUserGesture:makeString("location.href = "_s, destination, ";"_s).createNSString().get() completionHandler:nil];
}

static void pushStateAfterEvaluateJSNavigate(WKWebView *webView, ASCIILiteral destination)
{
    // Do a call to evaluateJavaScript (with user gesture) *BEFORE* the pushState and make sure it doesn't count
    // as a user gesture for the pushState().
    __block bool didRunScript = false;
    [webView evaluateJavaScript:@"window.foo = 1;" completionHandler:^(id, NSError *) {
        didRunScript = true;
    }];
    TestWebKitAPI::Util::run(&didRunScript);
    pushStateNavigate(webView, destination);
}

template<auto navigate>
class WKBackForwardListSkipItemsTestBase : public testing::Test {
public:
    static void SetUpTestSuite() { s_fixture = setupBackForwardListWithItemsWithoutUserGesture(navigate); }
    static void TearDownTestSuite() { s_fixture.reset(); }
    static std::optional<SkipItemsBackForwardListFixture> s_fixture;
};
template<auto navigate>
std::optional<SkipItemsBackForwardListFixture> WKBackForwardListSkipItemsTestBase<navigate>::s_fixture;

class WKBackForwardListSkipItemsPushStateTest : public WKBackForwardListSkipItemsTestBase<pushStateNavigate> { };
class WKBackForwardListSkipItemsFragmentTest : public WKBackForwardListSkipItemsTestBase<fragmentNavigate> { };
class WKBackForwardListSkipItemsPushStateAfterEvaluateJSTest : public WKBackForwardListSkipItemsTestBase<pushStateAfterEvaluateJSNavigate> { };

TEST_F(WKBackForwardListSkipItemsPushStateTest, BackForwardNavigationSkipsItemsWithoutUserGesture)
{
    runBackForwardNavigationSkipsItemsWithoutUserGestureCheck(*s_fixture);
}

TEST_F(WKBackForwardListSkipItemsPushStateTest, JSHistoryBackDoesNotSkipItemsWithoutUserGesture)
{
    runJSHistoryBackDoesNotSkipItemsWithoutUserGestureCheck(*s_fixture);
}

TEST_F(WKBackForwardListSkipItemsFragmentTest, BackForwardNavigationSkipsItemsWithoutUserGesture)
{
    runBackForwardNavigationSkipsItemsWithoutUserGestureCheck(*s_fixture);
}

TEST_F(WKBackForwardListSkipItemsFragmentTest, JSHistoryBackDoesNotSkipItemsWithoutUserGesture)
{
    runJSHistoryBackDoesNotSkipItemsWithoutUserGestureCheck(*s_fixture);
}

TEST_F(WKBackForwardListSkipItemsPushStateAfterEvaluateJSTest, BackForwardNavigationSkipsItemsWithoutUserGesture)
{
    runBackForwardNavigationSkipsItemsWithoutUserGestureCheck(*s_fixture);
}

TEST_F(WKBackForwardListSkipItemsPushStateAfterEvaluateJSTest, JSHistoryBackDoesNotSkipItemsWithoutUserGesture)
{
    runJSHistoryBackDoesNotSkipItemsWithoutUserGestureCheck(*s_fixture);
}

TEST(WKBackForwardList, BackForwardListAsAPIArrayWithLimitRespectsLimit)
{
    // bf list: url1 -> url2 -> url2#a (no UG) -> url2#b (no UG) -> url2#c (no UG) -> url3 **
    // Raw back entry count is 5; the filter only exposes 2 items in the back list (url1, url2).
    auto fixture = setupBackForwardListWithItemsWithoutUserGesture(pushStateNavigate);
    EXPECT_EQ([fixture.webView backForwardList].backList.count, 2U);

    WKBackForwardListRef list = WKPageGetBackForwardList([fixture.webView _pageForTesting]);

    // Limit must cap the array; once limit exceeds the visible count, the visible count is the cap.
    EXPECT_EQ(0u, WKArrayGetSize(adoptWK(WKBackForwardListCopyBackListWithLimit(list, 0)).get()));
    EXPECT_EQ(1u, WKArrayGetSize(adoptWK(WKBackForwardListCopyBackListWithLimit(list, 1)).get()));
    EXPECT_EQ(2u, WKArrayGetSize(adoptWK(WKBackForwardListCopyBackListWithLimit(list, 2)).get()));
    EXPECT_EQ(2u, WKArrayGetSize(adoptWK(WKBackForwardListCopyBackListWithLimit(list, 3)).get()));
    EXPECT_EQ(2u, WKArrayGetSize(adoptWK(WKBackForwardListCopyBackListWithLimit(list, 100)).get()));

    // Navigate to url1 so the visible items are in the forward list:
    [fixture.webView goBack];
    [fixture.navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    [fixture.webView goBack];
    [fixture.navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_STREQ([fixture.webView URL].absoluteString.UTF8String, [fixture.url1 absoluteString].UTF8String);
    EXPECT_EQ([fixture.webView backForwardList].forwardList.count, 2U);

    EXPECT_EQ(0u, WKArrayGetSize(adoptWK(WKBackForwardListCopyForwardListWithLimit(list, 0)).get()));
    EXPECT_EQ(1u, WKArrayGetSize(adoptWK(WKBackForwardListCopyForwardListWithLimit(list, 1)).get()));
    EXPECT_EQ(2u, WKArrayGetSize(adoptWK(WKBackForwardListCopyForwardListWithLimit(list, 2)).get()));
    EXPECT_EQ(2u, WKArrayGetSize(adoptWK(WKBackForwardListCopyForwardListWithLimit(list, 3)).get()));
    EXPECT_EQ(2u, WKArrayGetSize(adoptWK(WKBackForwardListCopyForwardListWithLimit(list, 100)).get()));
}

TEST(WKBackForwardList, BackForwardNavigationSkipsItemsWithoutUserGestureSubframe)
{
    TestWebKitAPI::HTTPServer server({
        { "/source.html"_s, { "foo"_s } },
        { "/destination.html"_s, { "<iframe src='iframe.html'></iframe>"_s } },
        { "/iframe.html"_s, { "<script>onload = () => { setTimeout(() => { history.pushState(null, document.title, '#'); }, 0); };</script>"_s } },
    }, TestWebKitAPI::HTTPServer::Protocol::Http);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] init]);

    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    // After this load, the bf list is:
    // (source)*
    [webView loadRequest:server.request("/source.html"_s)];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // After this load, the bf list is:
    // (source) - (destination)*
    [webView loadRequest:server.request("/destination.html"_s)];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // Wait for the subframe to call pushState(). The API-visible backList is filtered
    // so we poll history.length which reflects the unfiltered count.
    while ([[webView objectByEvaluatingJavaScript:@"history.length"] integerValue] < 3)
        TestWebKitAPI::Util::spinRunLoop();

    // After the push state without user gesture in the iframe, the bf list is:
    // (source) - (destination) - [destination`]*
    // Because the current item has no user gesture, going back would skip the previous item
    // that *does* have a user gesture. So the back list count should be 1, not 2.
    EXPECT_EQ([webView backForwardList].backList.count, 1U);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // We should be back to source.html since we would have ignored the history item
    // added by the subframe without user interaction.
    // The bf list should look like:
    // (source)* - (destination) - [destination`]
    EXPECT_EQ([webView backForwardList].backList.count, 0U);
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, server.request("/source.html"_s).URL.absoluteString.UTF8String);

    [webView goForward];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // Going forward skips the middle item (which has a user gesture) to the final item.
    // So the list is once again:
    // (source) - (destination) - [destination`]*
    // Like before, vecause the current item has no user gesture, going back would skip the previous item
    // that *does* have a user gesture. So the back list count should be 1, not 2.
    EXPECT_EQ([webView backForwardList].backList.count, 1U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, server.request("/destination.html"_s).URL.absoluteString.UTF8String);
}

TEST(WKBackForwardList, BackForwardNavigationSkipsClientSideRedirectWithCOOP)
{
    TestWebKitAPI::HTTPServer server({
        { "/source.html"_s, { "<a id='testLink' href='form.html'>click me</a>"_s } },
        { "/form.html"_s, { "<body><form id='testForm' method='POST' action='redirect.html'><input type='submit' value='submit'></form><script>document.getElementById('testForm').submit()</script></body>"_s } },
        { "/redirect.html"_s, { { { "Content-Type"_s, "text/html"_s }, { "cross-origin-opener-policy"_s, "same-origin"_s } }, "<head><meta http-equiv='refresh' content='0; url=destination.html'></head>"_s } },
        { "/destination.html"_s, { "foo"_s } },
    }, TestWebKitAPI::HTTPServer::Protocol::Https);

    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:server.request("/source.html"_s)];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView evaluateJavaScript:@"document.getElementById('testLink').click()" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_EQ([webView backForwardList].backList.count, 1U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, server.request("/form.html"_s).URL.absoluteString.UTF8String);

    // Wait for form submission to happen.
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_EQ([webView backForwardList].backList.count, 1U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, server.request("/redirect.html"_s).URL.absoluteString.UTF8String);

    // Wait for redirect to finish.
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_EQ([webView backForwardList].backList.count, 1U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, server.request("/destination.html"_s).URL.absoluteString.UTF8String);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_EQ([webView backForwardList].backList.count, 0U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 1U);
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, server.request("/source.html"_s).URL.absoluteString.UTF8String);
}

static std::pair<RetainPtr<WKWebView>, RetainPtr<TestNavigationDelegate>> webViewWithFormSubmissionInBackList(const TestWebKitAPI::HTTPServer& server)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration preferences] _setUsesPageCache:NO];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:server.request("/form.html"_s)];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.getElementById('testForm').submit()" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ("/result.html", [webView URL].path);

    [webView loadRequest:server.request("/other.html"_s)];
    [navigationDelegate waitForDidFinishNavigation];

    return { WTF::move(webView), WTF::move(navigationDelegate) };
}

static TestWebKitAPI::HTTPServer formSubmissionServer()
{
    return TestWebKitAPI::HTTPServer({
        { "/form.html"_s, { "<body><form id='testForm' method='POST' action='result.html'><input name='field' value='value'></form></body>"_s } },
        { "/result.html"_s, { "result"_s } },
        { "/other.html"_s, { "other"_s } },
    });
}

TEST(WKBackForwardList, GoBackToFormSubmissionResubmitsWithinSameNavigation)
{
    auto server = formSubmissionServer();
    auto [webView, navigationDelegate] = webViewWithFormSubmissionInBackList(server);

    __block bool sawFormResubmission = false;
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        if (action.navigationType == WKNavigationTypeFormResubmitted)
            sawFormResubmission = true;
        decisionHandler(WKNavigationActionPolicyAllow);
    };
    __block bool didFailProvisionalNavigation = false;
    navigationDelegate.get().didFailProvisionalNavigation = ^(WKWebView *, WKNavigation *, NSError *) {
        didFailProvisionalNavigation = true;
    };
    __block RetainPtr<WKNavigation> finishedNavigation;
    __block bool didFinishNavigation = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *navigation) {
        finishedNavigation = navigation;
        didFinishNavigation = true;
    };

    RetainPtr backNavigation = [webView goBack];
    TestWebKitAPI::Util::run(&didFinishNavigation);

    EXPECT_TRUE(sawFormResubmission);
    EXPECT_FALSE(didFailProvisionalNavigation);
    EXPECT_EQ(finishedNavigation, backNavigation);
    EXPECT_WK_STREQ("/result.html", [webView URL].path);
}

TEST(WKBackForwardList, GoBackToFormSubmissionDeclinedResubmissionFailsNavigation)
{
    auto server = formSubmissionServer();
    auto [webView, navigationDelegate] = webViewWithFormSubmissionInBackList(server);

    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        decisionHandler(action.navigationType == WKNavigationTypeFormResubmitted ? WKNavigationActionPolicyCancel : WKNavigationActionPolicyAllow);
    };
    __block unsigned failedProvisionalNavigationCount = 0;
    __block RetainPtr<WKNavigation> failedNavigation;
    __block RetainPtr<NSError> failedNavigationError;
    __block bool didFailProvisionalNavigation = false;
    navigationDelegate.get().didFailProvisionalNavigation = ^(WKWebView *, WKNavigation *navigation, NSError *error) {
        ++failedProvisionalNavigationCount;
        failedNavigation = navigation;
        failedNavigationError = error;
        didFailProvisionalNavigation = true;
    };

    RetainPtr backNavigation = [webView goBack];
    TestWebKitAPI::Util::run(&didFailProvisionalNavigation);

    EXPECT_EQ(failedProvisionalNavigationCount, 1U);
    EXPECT_EQ(failedNavigation, backNavigation);
    EXPECT_WK_STREQ(NSURLErrorDomain, [failedNavigationError domain]);
    EXPECT_EQ([failedNavigationError code], NSURLErrorCancelled);
    EXPECT_FALSE([webView isLoading]);
    EXPECT_WK_STREQ("/other.html", [webView URL].path);
}

TEST(WKBackForwardList, BackForwardNavigationLandsOnInitialItemPastJSChain)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // url1 is the only user-gesture entry in history. Push two JS-without-gesture entries on top
    // so the back chain extends all the way to the start of history. The filter must land on
    // url1 rather than falling back to the first item in the chain.
    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, document.title, location.pathname + '#a');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, document.title, location.pathname + '#b');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_TRUE(webView.get().backForwardList.currentItem._wasCreatedByJSWithoutUserInteraction);

    // Raw bf list: url1 - url1#a (no user gesture) - url1#b (no user gesture)*
    // Filtered back list should contain only url1.
    EXPECT_EQ([webView backForwardList].backList.count, 1U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);
    EXPECT_STREQ([webView backForwardList].backItem.URL.absoluteString.UTF8String, [url1 absoluteString].UTF8String);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url1 absoluteString].UTF8String);
    EXPECT_EQ([webView backForwardList].backList.count, 0U);
}

static void runBackForwardNavigationDoesNotSkipItemsWithUserGestureTest(Function<void(WKWebView *, ASCIILiteral fragment)>&& navigate)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    // Test case: url1 -> url2 -> url2#a (with user gesture)
    // No item should be skipped when navigating backwards or forwards.

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // Add back/forward list items without user gestures.
    navigate(webView.get(), "#a"_s);
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    RetainPtr expectedURLString = makeString(String([url2 absoluteString]), "#a"_s).createNSString();
    EXPECT_WK_STREQ([lastNavigation _request].URL.absoluteString.UTF8String, expectedURLString.get().UTF8String);

    RetainPtr lastURL = [webView URL];
    EXPECT_FALSE([lastURL isEqual:url2]);

    EXPECT_FALSE(webView.get().backForwardList.backItem._wasCreatedByJSWithoutUserInteraction);
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_WK_STREQ([lastNavigation _request].URL.absoluteString.UTF8String, [url2 absoluteString].UTF8String);

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url2 absoluteString].UTF8String);

    EXPECT_FALSE(webView.get().backForwardList.backItem._wasCreatedByJSWithoutUserInteraction);
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url1 absoluteString].UTF8String);

    [webView goForward];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url2 absoluteString].UTF8String);

    [webView goForward];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    expectedURLString = makeString(String([url2 absoluteString]), "#a"_s).createNSString();
    EXPECT_WK_STREQ([lastNavigation _request].URL.absoluteString.UTF8String, expectedURLString.get().UTF8String);

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [lastURL absoluteString].UTF8String);
}

TEST(WKBackForwardList, BackForwardNavigationDoesNotSkipItemsWithUserGesturePushState)
{
    runBackForwardNavigationDoesNotSkipItemsWithUserGestureTest([](WKWebView *webView, ASCIILiteral fragment) {
        [webView evaluateJavaScript:makeString("history.pushState(null, document.title, location.pathname + '"_s, fragment, "');"_s).createNSString().get() completionHandler:nil];
    });
}

TEST(WKBackForwardList, BackForwardNavigationDoesNotSkipItemsWithUserGestureFragment)
{
    runBackForwardNavigationDoesNotSkipItemsWithUserGestureTest([](WKWebView *webView, ASCIILiteral fragment) {
        [webView evaluateJavaScript:makeString("location.href = location.pathname + '"_s, fragment, "';"_s).createNSString().get() completionHandler:nil];
    });
}

TEST(WKBackForwardList, BackForwardNavigationDoesNotSkipItemsFromLoadRequest)
{
    runBackForwardNavigationDoesNotSkipItemsWithUserGestureTest([](WKWebView *webView, ASCIILiteral fragment) {
        auto newURLString = makeString(String([webView URL].absoluteString), fragment);
        [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:newURLString.createNSString().get()]).get()]).get()];
    });
}

TEST(WKBackForwardList, BackForwardNavigationDoesNotSkipItemsWithRecentUserGesturePushState)
{
    runBackForwardNavigationDoesNotSkipItemsWithUserGestureTest([](WKWebView *webView, ASCIILiteral fragment) {
        // Call pushState() in a setTimeout() so that it has a recent user gesture but not a current one.
        [webView evaluateJavaScript:makeString("setTimeout(() => { history.pushState(null, document.title, location.pathname + '"_s, fragment, "'); }, 0);"_s).createNSString().get() completionHandler:nil];
    });
}

TEST(WKBackForwardList, BackForwardNavigationDoesNotSkipItemsWithRecentUserGestureFragment)
{
    runBackForwardNavigationDoesNotSkipItemsWithUserGestureTest([](WKWebView *webView, ASCIILiteral fragment) {
        // Do fragment navigation in a setTimeout() so that it has a recent user gesture but not a current one.
        [webView evaluateJavaScript:makeString("setTimeout(() => { location.href = location.pathname + '"_s, fragment, "'; }, 0);"_s).createNSString().get() completionHandler:nil];
    });
}

TEST(WKBackForwardList, BackForwardNavigationDoesNotSkipUpdatedItemWithRecentUserGesture)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"fragment-navigation-before-load-event" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [navigationDelegate waitForDidFinishNavigation];

    // Page navigated to #fragment before the load event.
    RetainPtr expectedURLString = makeString(String([url2 absoluteString]), "#fragment"_s).createNSString();
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, expectedURLString.get().UTF8String);

    // Navigate with a user gesture.
    [webView evaluateJavaScript:@"location.href = location.pathname + '#otherFragment';" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // Should go back to #fragment.
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, expectedURLString.get().UTF8String);
}

TEST(WKBackForwardList, BackNavigationHijacking)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, null, '');" completionHandler:nil];
    __block bool ranJS = false;
    [webView _evaluateJavaScriptWithoutUserGesture:@"onpopstate = (e) => { history.forward(); };false" completionHandler:^(id, NSError *) {
        ranJS = true;
    }];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    TestWebKitAPI::Util::run(&ranJS);

    // At this point, the bf list is:
    // url1 - url1` (no user gesture)*

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url2 absoluteString].UTF8String);

    // At this point, the bf list is:
    // url1 - url1` (no user gesture) - url2*

    EXPECT_TRUE(webView.get().backForwardList.backItem._wasCreatedByJSWithoutUserInteraction);
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url1 absoluteString].UTF8String);

    // At this point, the bf list is:
    // url1* - url1` (no user gesture) - url2

    TestWebKitAPI::Util::spinRunLoop(10);
    usleep(100000);
    TestWebKitAPI::Util::spinRunLoop(10);

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url1 absoluteString].UTF8String);
}

TEST(WKBackForwardList, BackForwardListRemoveAndAddSubframes)
{
    auto indexHTML = "<iframe id='1' src='/frame1'></iframe>"
        "<iframe id='2' src='/frame2'></iframe>"_s;
    TestWebKitAPI::HTTPServer server({
        { "/index"_s, { indexHTML } },
        { "/frame1"_s, { ""_s } },
        { "/frame2"_s, { "<script> alert('frame2'); </script>"_s } },
        { "/frame3"_s, { "<script> alert('frame3'); </script>"_s } },
    }, TestWebKitAPI::HTTPServer::Protocol::Https);
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);
    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    webView.get().UIDelegate = uiDelegate.get();

    [webView loadRequest:server.request("/index"_s)];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "frame2");

    [webView _frames:^(_WKFrameTreeNode *mainFrame) {
        [webView evaluateJavaScript:@"location.href = '/frame3'" inFrame:mainFrame.childFrames[1].info inContentWorld:WKContentWorld.pageWorld completionHandler:nil];
    }];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "frame3");

    auto removeAndAddFrame = @"let frame = document.getElementById('1');"
        "frame.parentNode.removeChild(frame);"
        "let newFrame = document.createElement('iframe');"
        "newFrame.src = '/frame1';"
        "document.body.appendChild(newFrame);";
    __block bool done = false;
    [webView evaluateJavaScript:removeAndAddFrame completionHandler:^(id, NSError *) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView goBack];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "frame2");

    __block auto expectedFrameURL = server.request("/frame2"_s).URL.absoluteString.UTF8String;
    [webView evaluateJavaScript:@"document.getElementById('2').contentWindow.location.href" completionHandler:^(id result, NSError *) {
        EXPECT_WK_STREQ(expectedFrameURL, [result UTF8String]);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(WKBackForwardList, SessionStateTitleTruncation)
{
    TestWebKitAPI::HTTPServer server({
        { "/"_s, { "<script>document.title='a'.repeat(10000);window.history.pushState({}, '', window.location+'?a=b');</script>"_s } }
    });

    RetainPtr webView = adoptNS([WKWebView new]);
    [webView loadRequest:server.request()];
    while (!webView.get().canGoBack)
        TestWebKitAPI::Util::spinRunLoop();
    while (webView.get()._sessionState.data.length < 1000u)
        TestWebKitAPI::Util::spinRunLoop();
    _WKSessionState *sessionState = webView.get()._sessionState;
    NSData *stateData = sessionState.data;
    EXPECT_LT(stateData.length, 2000u);
}

TEST(WKBackForwardList, RestoreSessionStateResetProvisionalItem)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] init]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    [webView synchronouslyGoBack];
    [webView synchronouslyGoForward];

    RetainPtr sessionState = [webView _sessionStateWithFilter:^BOOL(WKBackForwardListItem *item) {
        return [item.URL isEqual:[NSURL URLWithString:loadableURL1]];
    }];
    [webView _restoreSessionState:sessionState.get() andNavigate:NO];
    [[webView backForwardList] currentItem];
}

TEST(WKBackForwardList, GoBackToPageAfterNavigatingIframeAndRestoringSession)
{
    TestWebKitAPI::HTTPServer server({
        { "/example"_s, { "<iframe src='/a'></iframe>"_s } },
        { "/a"_s, { "<script>alert('a');</script>"_s } },
        { "/b"_s, { "<script>alert('b');</script>"_s } },
    });
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);
    [webView loadRequest:server.request("/example"_s)];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "a");

    [webView evaluateJavaScript:@"document.querySelector('iframe').src = '/b';" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "b");

    [webView loadRequest:server.requestWithLocalhost("/example"_s)];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "a");

    [webView _restoreSessionState:[webView _sessionState] andNavigate:NO];
    [webView goBack];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "b");
    EXPECT_WK_STREQ([webView URL].absoluteString, server.request("/example"_s).URL.absoluteString.UTF8String);
}

static RetainPtr<NSURL> createDirectoryWithFileIframePage()
{
    RetainPtr directory = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
    EXPECT_TRUE([NSFileManager.defaultManager createDirectoryAtURL:directory.get() withIntermediateDirectories:YES attributes:nil error:nil]);
    EXPECT_TRUE([@"<iframe src='child.html'></iframe>" writeToURL:[directory URLByAppendingPathComponent:@"main.html"] atomically:YES encoding:NSUTF8StringEncoding error:nil]);
    EXPECT_TRUE([@"child" writeToURL:[directory URLByAppendingPathComponent:@"child.html"] atomically:YES encoding:NSUTF8StringEncoding error:nil]);
    return directory;
}

static RetainPtr<WKWebView> createWebViewWithoutSiteIsolation()
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    TestWebKitAPI::setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", false);
    return adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
}

struct FileIframeLoadResult {
    bool processTerminated { false };
    bool navigationFailed { false };
    bool childFrameLoaded { false };
};

static FileIframeLoadResult waitForFileIframeLoad(TestNavigationDelegate *delegate, void (^startLoad)(void))
{
    __block FileIframeLoadResult result;
    __block bool done = false;
    delegate.didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        done = true;
    };
    delegate.didFailProvisionalNavigation = ^(WKWebView *, WKNavigation *, NSError *) {
        result.navigationFailed = true;
        done = true;
    };
    delegate.didFailNavigation = ^(WKWebView *, WKNavigation *, NSError *) {
        result.navigationFailed = true;
        done = true;
    };
    delegate.webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        result.processTerminated = true;
        done = true;
    };
    delegate.didFinishLoadWithRequestInFrame = ^(WKWebView *, NSURLRequest *request, WKFrameInfo *frame) {
        if (!frame.isMainFrame && [request.URL.lastPathComponent isEqualToString:@"child.html"])
            result.childFrameLoaded = true;
    };
    startLoad();
    TestWebKitAPI::Util::run(&done);
    delegate.didFinishNavigation = nil;
    delegate.didFailProvisionalNavigation = nil;
    delegate.didFailNavigation = nil;
    delegate.webContentProcessDidTerminate = nil;
    delegate.didFinishLoadWithRequestInFrame = nil;
    return result;
}

TEST(WKBackForwardList, ReloadAfterWebContentTerminationWithFileIframe)
{
    RetainPtr directory = createDirectoryWithFileIframePage();
    RetainPtr mainURL = [directory URLByAppendingPathComponent:@"main.html"];

    RetainPtr webView = createWebViewWithoutSiteIsolation();
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    auto result = waitForFileIframeLoad(delegate.get(), ^{
        [webView loadFileURL:mainURL.get() allowingReadAccessToURL:directory.get()];
    });
    EXPECT_FALSE(result.processTerminated);
    EXPECT_FALSE(result.navigationFailed);
    EXPECT_TRUE(result.childFrameLoaded);

    [webView _killWebContentProcessAndResetState];

    result = waitForFileIframeLoad(delegate.get(), ^{
        [webView reload];
    });
    EXPECT_FALSE(result.processTerminated);
    EXPECT_FALSE(result.navigationFailed);
    EXPECT_TRUE(result.childFrameLoaded);

    [NSFileManager.defaultManager removeItemAtURL:directory.get() error:nil];
}

TEST(WKBackForwardList, InteractionStateRestorationWithFileIframe)
{
    RetainPtr directory = createDirectoryWithFileIframePage();
    RetainPtr mainURL = [directory URLByAppendingPathComponent:@"main.html"];

    RetainPtr webView = createWebViewWithoutSiteIsolation();
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    auto result = waitForFileIframeLoad(delegate.get(), ^{
        [webView loadFileURL:mainURL.get() allowingReadAccessToURL:directory.get()];
    });
    EXPECT_FALSE(result.processTerminated);
    EXPECT_FALSE(result.navigationFailed);
    EXPECT_TRUE(result.childFrameLoaded);

    RetainPtr interactionState = [webView interactionState];

    RetainPtr restoredWebView = createWebViewWithoutSiteIsolation();
    RetainPtr restoredDelegate = adoptNS([TestNavigationDelegate new]);
    [restoredWebView setNavigationDelegate:restoredDelegate.get()];

    result = waitForFileIframeLoad(restoredDelegate.get(), ^{
        [restoredWebView setInteractionState:interactionState.get()];
    });
    EXPECT_FALSE(result.processTerminated);
    EXPECT_FALSE(result.navigationFailed);
    EXPECT_TRUE(result.childFrameLoaded);
    EXPECT_WK_STREQ([restoredWebView URL].absoluteString, mainURL.get().absoluteString);

    [NSFileManager.defaultManager removeItemAtURL:directory.get() error:nil];
}

TEST(WKBackForwardList, RestoreSessionForSiteWithCOOP)
{
    TestWebKitAPI::HTTPServer server({
        { "/main"_s, { { { "Content-Type"_s, "text/html"_s }, { "cross-origin-opener-policy"_s, "same-origin"_s } }, "<p>main</p><iframe src='/frame'></iframe>"_s } },
        { "/frame"_s, { "<p>iframe</p><script>alert(location.href + ' is loaded');</script>"_s } },
    }, TestWebKitAPI::HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "https://example.com/frame is loaded");

    RetainPtr webView2 = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView2.get().navigationDelegate = navigationDelegate.get();
    [webView2 _restoreSessionState:[webView _sessionState] andNavigate:YES];
    EXPECT_WK_STREQ([webView2 _test_waitForAlert], "https://example.com/frame is loaded");
}

enum class ShouldEnablePageCache : bool { No, Yes };
static void runGoBackAfterNavigatingSameSiteIframe(ShouldEnablePageCache shouldEnablePageCache)
{
    TestWebKitAPI::HTTPServer server({
        { "/main"_s, { "<iframe id='iframe' src='/frame'></iframe>"_s } },
        { "/frame"_s, { "hi"_s } },
    }, TestWebKitAPI::HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().pageCacheEnabled = shouldEnablePageCache == ShouldEnablePageCache::Yes;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
    [configuration setProcessPool:processPool.get()];
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();
    static bool didCommitLoadForAllFrames = false;
    static unsigned expectedCommittedFrameSize = 2;
    static Vector<RetainPtr<WKFrameInfo>> committedFrames;
    navigationDelegate.get().didCommitLoadWithRequestInFrame = makeBlockPtr([&](WKWebView *, NSURLRequest *, WKFrameInfo *frameInfo) {
        committedFrames.append(frameInfo);
        if (committedFrames.size() == expectedCommittedFrameSize)
            didCommitLoadForAllFrames = true;
    }).get();

    // After initial loading, page has a main frame and a same-site iframe.
    didCommitLoadForAllFrames = false;
    expectedCommittedFrameSize = 2;
    committedFrames.clear();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    TestWebKitAPI::Util::run(&didCommitLoadForAllFrames);
    EXPECT_TRUE([committedFrames[0] isMainFrame]);
    EXPECT_WK_STREQ([committedFrames[0] request].URL.absoluteString, "https://example.com/main");
    EXPECT_FALSE([committedFrames[1] isMainFrame]);
    EXPECT_WK_STREQ([committedFrames[1] request].URL.absoluteString, "https://example.com/frame");
    committedFrames.clear();
    didCommitLoadForAllFrames = false;

    // Navigate iframe cross-site.
    expectedCommittedFrameSize = 1;
    [webView evaluateJavaScript:@"document.getElementById('iframe').src = 'https://frame.com/frame'" completionHandler:nil];
    TestWebKitAPI::Util::run(&didCommitLoadForAllFrames);
    EXPECT_FALSE([committedFrames[0] isMainFrame]);
    EXPECT_WK_STREQ([committedFrames[0] request].URL.absoluteString, "https://frame.com/frame");
    committedFrames.clear();
    didCommitLoadForAllFrames = false;

    // Navigate main frame cross-site.
    expectedCommittedFrameSize = 1;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example2.com/frame"]]];
    TestWebKitAPI::Util::run(&didCommitLoadForAllFrames);
    EXPECT_TRUE([committedFrames[0] isMainFrame]);
    EXPECT_WK_STREQ([committedFrames[0] request].URL.absoluteString, "https://example2.com/frame");
    committedFrames.clear();
    didCommitLoadForAllFrames = false;

    EXPECT_EQ(YES, [webView canGoBack]);
    EXPECT_EQ([webView backForwardList].backList.count, 2U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);

    // Navigate main frame back.
    // For page cache case, iframe is not reloaded, so there is only one commit.
    expectedCommittedFrameSize = shouldEnablePageCache == ShouldEnablePageCache::Yes ? 1 : 2;
    [webView goBack];

    TestWebKitAPI::Util::run(&didCommitLoadForAllFrames);
    EXPECT_WK_STREQ([webView URL].absoluteString, @"https://example.com/main");
    EXPECT_TRUE([committedFrames[0] isMainFrame]);
    EXPECT_WK_STREQ([committedFrames[0] request].URL.absoluteString, "https://example.com/main");
    if (expectedCommittedFrameSize == 1) {
        EXPECT_FALSE([[webView firstChildFrame] isMainFrame]);
        EXPECT_WK_STREQ([[webView firstChildFrame] request].URL.absoluteString, "https://frame.com/frame");
    } else {
        EXPECT_FALSE([committedFrames[1] isMainFrame]);
        EXPECT_WK_STREQ([committedFrames[1] request].URL.absoluteString, "https://frame.com/frame");
    }
}

TEST(WKBackForwardList, PageCacheGoBackAfterNavigatingSameSiteIframe)
{
    runGoBackAfterNavigatingSameSiteIframe(ShouldEnablePageCache::Yes);
}

TEST(WKBackForwardList, NoPageCacheGoBackAfterNavigatingSameSiteIframe)
{
    runGoBackAfterNavigatingSameSiteIframe(ShouldEnablePageCache::No);
}

TEST(WKBackForwardList, RemoveAllItems)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL3]]];
    [webView _test_waitForDidFinishNavigation];

    WKBackForwardList *list = [webView backForwardList];
    EXPECT_EQ(list.backList.count, (NSUInteger)2);
    EXPECT_EQ(list.forwardList.count, (NSUInteger)0);

    [list _removeAllItems];

    EXPECT_EQ(list.backList.count, (NSUInteger)0);
    EXPECT_EQ(list.forwardList.count, (NSUInteger)0);
    EXPECT_EQ(list.currentItem, nil);
}

TEST(WKBackForwardList, ClearKeepsCurrentItem)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL3]]];
    [webView _test_waitForDidFinishNavigation];

    [webView goBack];
    [webView _test_waitForDidFinishNavigation];

    // entries = [A, B(current), C]
    WKBackForwardList *list = [webView backForwardList];
    EXPECT_EQ(list.backList.count, (NSUInteger)1);
    EXPECT_EQ(list.forwardList.count, (NSUInteger)1);
    EXPECT_STREQ([[list.currentItem URL] absoluteString].UTF8String, loadableURL2.UTF8String);

    [list _clear];

    // Only the current item should remain.
    EXPECT_EQ(list.backList.count, (NSUInteger)0);
    EXPECT_EQ(list.forwardList.count, (NSUInteger)0);
    EXPECT_STREQ([[list.currentItem URL] absoluteString].UTF8String, loadableURL2.UTF8String);
}

TEST(WKBackForwardList, ClearWithSingleItemDoesNothing)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [webView _test_waitForDidFinishNavigation];

    WKBackForwardList *list = [webView backForwardList];
    EXPECT_EQ(list.backList.count, (NSUInteger)0);
    EXPECT_EQ(list.forwardList.count, (NSUInteger)0);

    [list _clear];

    // A single-item list should be unchanged.
    EXPECT_EQ(list.backList.count, (NSUInteger)0);
    EXPECT_EQ(list.forwardList.count, (NSUInteger)0);
    EXPECT_STREQ([[list.currentItem URL] absoluteString].UTF8String, loadableURL1.UTF8String);
}

TEST(WKBackForwardList, LoggingString)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    [webView _test_waitForDidFinishNavigation];

    NSString *description = [[webView backForwardList] _loggingStringForTesting];
    EXPECT_GT(description.length, 0U);
    EXPECT_TRUE([description containsString:@"no%20error"]);
}

TEST(WKBackForwardList, PageClosed)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] init]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)1);

    [webView _close];

    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)0);
    EXPECT_EQ([webView backForwardList].currentItem, nil);

    webView = nil;
    // If the deinit assertion fires this test will crash.
}

TEST(WKBackForwardList, RestoreFromStateAndSetItemsAsRestoredFromSession)
{
    // Exercise restoreFromState and setItemsAsRestoredFromSession (without filter)
    // by restoring session state via _restoreSessionState:andNavigate:YES.
    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];
    RetainPtr url3 = [NSBundle.test_resourcesBundle URLForResource:@"simple3" withExtension:@"html"];

    RetainPtr source = adoptNS([[WKWebView alloc] init]);
    [source loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [source _test_waitForDidFinishNavigation];
    [source loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [source _test_waitForDidFinishNavigation];
    [source loadRequest:[NSURLRequest requestWithURL:url3.get()]];
    [source _test_waitForDidFinishNavigation];

    _WKSessionState *sessionState = [source _sessionState];

    RetainPtr webView = adoptNS([[WKWebView alloc] init]);
    [webView _restoreSessionState:sessionState andNavigate:YES];
    [webView _test_waitForDidFinishNavigation];

    WKBackForwardList *list = [webView backForwardList];
    EXPECT_EQ(list.backList.count, (NSUInteger)2);
    EXPECT_EQ(list.forwardList.count, (NSUInteger)0);
    EXPECT_STREQ([[list.currentItem URL] absoluteString].UTF8String, [url3 absoluteString].UTF8String);
}

TEST(WKBackForwardList, BackwardSkipIteratesThroughConsecutiveJSItems)
{
    // Covers the while-loop in itemSkippingBackForwardItemsAddedByJSWithoutUserGesture
    // for the backward direction, plus the backward post-loop step.
    //
    // State: url1 -> url2 -> url2#a(JS) -> url2#b(JS, current)
    //
    // goBack: current is JS, item at -1 (url2#a) is also JS, so the while loop
    // iterates past it to url2 (non-JS). The backward post-loop then steps one
    // further to url1, which is the final navigation target.
    //
    // goForward from url1: url2 is immediately forward and is non-JS (main while
    // skipped), but url2#a and url2#b beyond it are JS, so the forward inner while
    // advances to url2#b.

    RetainPtr webView = adoptNS([[WKWebView alloc] init]);
    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, '', '#a');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, '', '#b');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_EQ([webView backForwardList].backList.count, 1U);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url1 absoluteString].UTF8String);
    EXPECT_EQ([webView backForwardList].backList.count, 0U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 1U);

    [webView goForward];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    RetainPtr expectedURL = makeString(String([url2 absoluteString]), "#b"_s).createNSString();
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, expectedURL.get().UTF8String);
    EXPECT_EQ([webView backForwardList].backList.count, 1U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);
}

TEST(WKBackForwardList, ForwardSkipIteratesThroughLeadingConsecutiveJSItems)
{
    // Covers the while-loop in itemSkippingBackForwardItemsAddedByJSWithoutUserGesture
    // for the forward direction when the immediately-forward item is JS.
    //
    // State: url1 -> url1#a(JS) -> url1#b(JS) -> url2
    //
    // Navigate directly to url1, then goForward: item at +1 is url1#a (JS), so the
    // main while iterates past url1#a and url1#b, reaching url2 (non-JS). Nothing
    // follows url2, so the inner while is skipped and we land on url2.

    RetainPtr webView = adoptNS([[WKWebView alloc] init]);
    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    RetainPtr url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, '', '#a');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, '', '#b');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:url2.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    // The state of the list right now is:
    // url1 -> url1#a(JS) -> url1#b(JS) -> url2*

    // backList is ordered oldest-first; firstObject is url1 (the original loadRequest item).
    WKBackForwardListItem *url1Item = [webView backForwardList].backList.firstObject;
    [webView goToBackForwardListItem:url1Item];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url1 absoluteString].UTF8String);

    [webView goForward];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url2 absoluteString].UTF8String);
    // The back list collapses past the JS chain to the user-gesture lifeline at idx 0:
    // [url1, url1#b]. url1#a is skipped because it's part of the JS chain anchored on url1.
    EXPECT_EQ([webView backForwardList].backList.count, 2U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);
}

TEST(WKBackForwardList, BackwardSkipReturnsNonJSItemWhenNothingFurtherBack)
{
    // Covers the guard in the backward post-loop of
    // itemSkippingBackForwardItemsAddedByJSWithoutUserGesture (line 660-662).
    //
    // State: url1 -> url1#a(JS, current)
    //
    // goBack: current is JS so we don't early-return. Item at -1 is url1 (non-JS)
    // so the main while is skipped. The backward post-loop tries to step one further
    // back (itemAtIndex(-2)) which is nil, so it returns originalItem (url1).

    RetainPtr webView = adoptNS([[WKWebView alloc] init]);
    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, '', '#a');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_TRUE([webView backForwardList].currentItem._wasCreatedByJSWithoutUserInteraction);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url1 absoluteString].UTF8String);
    EXPECT_EQ([webView backForwardList].backList.count, 0U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);
}

TEST(WKBackForwardList, ForwardSkipReturnsFirstJSItemWhenAllForwardItemsAreJS)
{
    // Create a back/forward list with the following state:
    // url1 -> url1#a(JS) -> url1#b(JS) -> url1#c(JS)
    //
    // Navigate to url1's item, and verify the API visible forward list is empty.

    RetainPtr webView = adoptNS([[WKWebView alloc] init]);
    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr url1 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];

    [webView loadRequest:[NSURLRequest requestWithURL:url1.get()]];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, '', '#a');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, '', '#b');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    [webView _evaluateJavaScriptWithoutUserGesture:@"history.pushState(null, '', '#c');" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    WKBackForwardListItem *url1Item = [webView backForwardList].backList.firstObject;
    [webView goToBackForwardListItem:url1Item];
    [navigationDelegate waitForDidFinishNavigationOrDidSameDocumentNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, [url1 absoluteString].UTF8String);

    EXPECT_EQ([webView backForwardList].backList.count, 0U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);
}

static void runGoBackAfterNavigatingSameSiteIframe2(ShouldEnablePageCache shouldEnablePageCache)
{
    TestWebKitAPI::HTTPServer server({
        { "/main"_s, { "<iframe id='iframe' src='/frame'></iframe>"_s } },
        { "/frame"_s, { "hi"_s } },
    }, TestWebKitAPI::HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().pageCacheEnabled = shouldEnablePageCache == ShouldEnablePageCache::Yes;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
    [configuration setProcessPool:processPool.get()];
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();
    static bool didCommitLoadForAllFrames = false;
    static unsigned expectedCommittedFrameSize = 2;
    static Vector<RetainPtr<WKFrameInfo>> committedFrames;
    navigationDelegate.get().didCommitLoadWithRequestInFrame = makeBlockPtr([&](WKWebView *, NSURLRequest *, WKFrameInfo *frameInfo) {
        committedFrames.append(frameInfo);
        if (committedFrames.size() == expectedCommittedFrameSize)
            didCommitLoadForAllFrames = true;
    }).get();

    // After initial loading, page has a main frame and a same-site iframe.
    didCommitLoadForAllFrames = false;
    expectedCommittedFrameSize = 2;
    committedFrames.clear();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    TestWebKitAPI::Util::run(&didCommitLoadForAllFrames);
    EXPECT_TRUE([committedFrames[0] isMainFrame]);
    EXPECT_WK_STREQ([committedFrames[0] request].URL.absoluteString, "https://example.com/main");
    EXPECT_FALSE([committedFrames[1] isMainFrame]);
    EXPECT_WK_STREQ([committedFrames[1] request].URL.absoluteString, "https://example.com/frame");
    committedFrames.clear();
    didCommitLoadForAllFrames = false;

    // Navigate iframe cross-site.
    expectedCommittedFrameSize = 1;
    [webView evaluateJavaScript:@"document.getElementById('iframe').src = 'https://frame.com/frame'" completionHandler:nil];
    TestWebKitAPI::Util::run(&didCommitLoadForAllFrames);
    EXPECT_FALSE([committedFrames[0] isMainFrame]);
    EXPECT_WK_STREQ([committedFrames[0] request].URL.absoluteString, "https://frame.com/frame");
    committedFrames.clear();
    didCommitLoadForAllFrames = false;

    // Navigate main frame same-site.
    expectedCommittedFrameSize = 1;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/frame"]]];
    TestWebKitAPI::Util::run(&didCommitLoadForAllFrames);
    EXPECT_TRUE([committedFrames[0] isMainFrame]);
    EXPECT_WK_STREQ([committedFrames[0] request].URL.absoluteString, "https://example.com/frame");
    committedFrames.clear();
    didCommitLoadForAllFrames = false;

    EXPECT_EQ(YES, [webView canGoBack]);
    EXPECT_EQ([webView backForwardList].backList.count, 2U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);

    // Navigate main frame back.
    // For page cache case, iframe is not reloaded, so there is only one commit.
    expectedCommittedFrameSize = shouldEnablePageCache == ShouldEnablePageCache::Yes ? 1 : 2;
    [webView goBack];

    TestWebKitAPI::Util::run(&didCommitLoadForAllFrames);
    EXPECT_WK_STREQ([webView URL].absoluteString, @"https://example.com/main");
    EXPECT_TRUE([committedFrames[0] isMainFrame]);
    EXPECT_WK_STREQ([committedFrames[0] request].URL.absoluteString, "https://example.com/main");
    if (expectedCommittedFrameSize == 1) {
        EXPECT_FALSE([[webView firstChildFrame] isMainFrame]);
        EXPECT_WK_STREQ([[webView firstChildFrame] request].URL.absoluteString, "https://frame.com/frame");
    } else {
        EXPECT_FALSE([committedFrames[1] isMainFrame]);
        EXPECT_WK_STREQ([committedFrames[1] request].URL.absoluteString, "https://frame.com/frame");
    }
}

TEST(WKBackForwardList, PageCacheGoBackAfterNavigatingSameSiteIframe2)
{
    runGoBackAfterNavigatingSameSiteIframe2(ShouldEnablePageCache::Yes);
}

TEST(WKBackForwardList, NoPageCacheGoBackAfterNavigatingSameSiteIframe2)
{
    runGoBackAfterNavigatingSameSiteIframe2(ShouldEnablePageCache::No);
}

TEST(WKBackForwardList, BackForwardNavigationSkipsPromiseRedirectWithoutUserInteraction)
{
    // When a web page asynchronously adds items to the session history after the load event,
    // the JavaScript visible session history should see the new entries... But the browser-visible
    // session history (like what the user sees when looking at the back/forward list buttons) now
    // hides these entries.
    //
    // This test uses both JavaScript and the WKBackForwardList API to verify both views of the
    // session history are as expected.

    TestWebKitAPI::HTTPServer server({
        { "/opener"_s, { "<a id='link' href='/pageA' target='_blank'>Open</a>"
            "<script>function clickLink() { document.getElementById('link').click(); }</script>"_s } },
        { "/pageA"_s, { "<script>"
            "window.onload = function() {"
            "  var data = new TextEncoder().encode('test data for hashing');"
            "  crypto.subtle.digest('SHA-256', data).then(function(hash) {"
            "    return crypto.subtle.importKey('raw', hash, { name: 'AES-CBC', length: 256 }, false, ['encrypt']);"
            "  }).then(function(key) {"
            "    var iv = new Uint8Array(16);"
            "    return crypto.subtle.encrypt({ name: 'AES-CBC', iv: iv }, key, data);"
            "  }).then(function(encrypted) {"
            "    window.location.href = '/pageB';"
            "  });"
            "};"
            "</script>"_s } },
        { "/pageB"_s, { "Page B"_s } },
        { "/pageC"_s, { "Page C"_s } },
        { "/pageD"_s, { "Page D"_s } },
    }, TestWebKitAPI::HTTPServer::Protocol::Http);

    RetainPtr openerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero]);
    [openerWebView configuration].preferences.javaScriptCanOpenWindowsAutomatically = YES;

    __block RetainPtr<TestWKWebView> popupWebView;
    __block bool popupCreated = false;
    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);

    __block bool sawPageBItemAdded = false;
    __block bool pageBItemWasFlaggedWhenAdded = false;
    navigationDelegate.get().backForwardListItemAdded = ^(WKBackForwardListItem *item) {
        if (![item.URL.path isEqualToString:@"/pageB"])
            return;
        sawPageBItemAdded = true;
        pageBItemWasFlaggedWhenAdded = item._wasCreatedByJSWithoutUserInteraction;
    };

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        popupWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        [popupWebView setNavigationDelegate:navigationDelegate.get()];
        popupCreated = true;
        return popupWebView.get();
    };
    [openerWebView setUIDelegate:uiDelegate.get()];

    RetainPtr openerNavigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    [openerWebView setNavigationDelegate:openerNavigationDelegate.get()];
    [openerWebView loadRequest:server.request("/opener"_s)];
    [openerNavigationDelegate waitForDidFinishNavigation];

    [openerWebView evaluateJavaScript:@"clickLink()" completionHandler:nil];
    TestWebKitAPI::Util::run(&popupCreated);

    // Wait for two navigations to finish: To page A, then to Page B.
    [navigationDelegate waitForDidFinishNavigation];
    [navigationDelegate waitForDidFinishNavigation];

    // Apps like Safari make decisions when an item is added, so the flag must already be set at that point.
    EXPECT_TRUE(sawPageBItemAdded);
    EXPECT_TRUE(pageBItemWasFlaggedWhenAdded);

    // Page A did some crypto operations in a promise chain.
    // At the end of that promise chain it did a JS redirect to page B.
    // So the session history looks like this:
    // (A) -> (B)*
    // Parenthesis indicates the page had no user interaction.
    // Asterisk indicates the current item.
    // JavaScript will always see the full session history, so the length there is 2.
    EXPECT_STREQ([[popupWebView stringByEvaluatingJavaScript:@"history.length"] UTF8String], "2");

    // But the API back/forward list ignores entries without user interaction.
    // Therefore both the backList and forwardList should be empty.
    EXPECT_EQ([popupWebView backForwardList].backList.count, 0U);
    EXPECT_EQ([popupWebView backForwardList].forwardList.count, 0U);

    [popupWebView loadRequest:server.request("/pageC"_s)];
    [navigationDelegate waitForDidFinishNavigation];

    // The history now looks like this:
    // (A) -> (B) -> C*
    // JavaScript sees all 3, but the API back/forward list only sees (B), which is where the
    // user presumably clicked a link to get to C.
    EXPECT_STREQ([[popupWebView stringByEvaluatingJavaScript:@"history.length"] UTF8String], "3");
    EXPECT_EQ([popupWebView backForwardList].backList.count, 1U);
    EXPECT_EQ([popupWebView backForwardList].forwardList.count, 0U);
    EXPECT_STREQ([popupWebView URL].absoluteString.UTF8String, server.request("/pageC"_s).URL.absoluteString.UTF8String);

    [popupWebView loadRequest:server.request("/pageD"_s)];
    [navigationDelegate waitForDidFinishNavigation];

    // The history now looks like this:
    // (A) -> (B) -> C -> D*
    // JavaScript sees all 4, the API back/forward list should see only 3.
    // C and D because they both have a user gesture, and (B) because it's where the
    // user presumably clicked a link to get to C.
    EXPECT_STREQ([[popupWebView stringByEvaluatingJavaScript:@"history.length"] UTF8String], "4");
    EXPECT_EQ([popupWebView backForwardList].backList.count, 2U);
    EXPECT_EQ([popupWebView backForwardList].forwardList.count, 0U);
    EXPECT_STREQ([popupWebView URL].absoluteString.UTF8String, server.request("/pageD"_s).URL.absoluteString.UTF8String);

    [popupWebView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    // The history now looks like this:
    // (A) -> (B) -> C* -> D
    EXPECT_EQ([popupWebView backForwardList].backList.count, 1U);
    EXPECT_EQ([popupWebView backForwardList].forwardList.count, 1U);
    EXPECT_STREQ([popupWebView URL].absoluteString.UTF8String, server.request("/pageC"_s).URL.absoluteString.UTF8String);

    [popupWebView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    // The history now looks like this:
    // (A) -> (B)* -> C -> D
    EXPECT_EQ([popupWebView backForwardList].backList.count, 0U);
    EXPECT_EQ([popupWebView backForwardList].forwardList.count, 2U);
    EXPECT_STREQ([popupWebView URL].absoluteString.UTF8String, server.request("/pageB"_s).URL.absoluteString.UTF8String);

    // Attempting to goBack now should simply fail.
    auto *navigation = [popupWebView goBack];
    EXPECT_NULL(navigation);
}

TEST(WKBackForwardList, CrossDocumentNavigationWithRecentUserGestureNotFlagged)
{
    TestWebKitAPI::HTTPServer server({
        { "/source"_s, { "Source page"_s } },
        { "/destination"_s, { "Destination page"_s } },
    }, TestWebKitAPI::HTTPServer::Protocol::Http);

    RetainPtr webView = adoptNS([[WKWebView alloc] init]);
    [webView _setDontResetTransientActivationAfterRunJavaScript:YES];
    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:server.request("/source"_s)];
    [navigationDelegate waitForDidFinishNavigation];

    // A pattern that's been seen is:
    // - JS intercepts link click with preventDefault()
    // - In an async callback, navigates via location.href = <...>
    // There is a 1-second user gesture forwarding window for such timers.
    // So sometimes when the load commits and the standard load history update takes place,
    // it's within the user gesture window, and the resulting back/forward list item is "normal"
    // Other times it takes longer than a second, and the resulting item is flagged as
    // "created by JS without user gesture"
    //
    // But in other places where we set that flag on a back/forward item we consider the
    // `lastActivationTimestamp` recency - Which gives 10 seconds of leniency.
    //
    // The code change to fix this issue was to allow for the same 10 seconds.
    // The test has to wait "longer than 1 second" to make sure it exercises the code change.
    NSString *destinationURL = server.request("/destination"_s).URL.absoluteString;
    [webView evaluateJavaScript:[NSString stringWithFormat:@"setTimeout(() => { location.href = '%@'; }, 1100);", destinationURL] completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, destinationURL.UTF8String);
    EXPECT_FALSE([webView backForwardList].currentItem._wasCreatedByJSWithoutUserInteraction);
    EXPECT_EQ([webView backForwardList].backList.count, 1U);
}

#if PLATFORM(MAC)
static bool evaluateBooleanWithoutUserGesture(WKWebView *webView, NSString *script)
{
    __block bool done = false;
    __block bool value = false;
    [webView _evaluateJavaScriptWithoutUserGesture:script completionHandler:^(id result, NSError *error) {
        EXPECT_NULL(error);
        value = [result boolValue];
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    return value;
}

TEST(WKBackForwardList, BackForwardNavigationDoesNotSkipPageWithConsumedUserActivation)
{
    TestWebKitAPI::HTTPServer server({
        { "/first"_s, { "First page"_s } },
        { "/second"_s, { "<body style='margin: 0; width: 100%; height: 100%' onclick='window.webkit.messageHandlers.testHandler.postMessage(\"clicked\")'></body>"_s } },
        { "/third"_s, { "Third page"_s } },
    }, TestWebKitAPI::HTTPServer::Protocol::Http);

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration addToWindow:YES]);
    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    __block bool clicked = false;
    [webView performAfterReceivingMessage:@"clicked" action:^{
        clicked = true;
    }];

    [webView loadRequest:server.request("/first"_s)];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:server.request("/second"_s)];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    [webView sendClickAtPoint:NSMakePoint(100, 100)];
    TestWebKitAPI::Util::run(&clicked);
    EXPECT_TRUE(evaluateBooleanWithoutUserGesture(webView.get(), @"internals.hasTransientActivation()"));

    // Something else consuming the activation doesn't change that the user interacted with this page.
    EXPECT_TRUE(evaluateBooleanWithoutUserGesture(webView.get(), @"internals.consumeTransientActivation()"));
    EXPECT_FALSE(evaluateBooleanWithoutUserGesture(webView.get(), @"internals.hasTransientActivation()"));

    [webView _evaluateJavaScriptWithoutUserGesture:@"location.href = '/third';" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_STREQ([webView URL].absoluteString.UTF8String, server.request("/third"_s).URL.absoluteString.UTF8String);
    EXPECT_STREQ([[webView stringByEvaluatingJavaScript:@"history.length"] UTF8String], "3");
    EXPECT_EQ([webView backForwardList].backList.count, 2U);
    EXPECT_STREQ([webView backForwardList].backItem.URL.absoluteString.UTF8String, server.request("/second"_s).URL.absoluteString.UTF8String);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_STREQ([webView URL].absoluteString.UTF8String, server.request("/second"_s).URL.absoluteString.UTF8String);
}
#endif

TEST(WKBackForwardList, BackButtonWorksAfterUserClickFromJSCreatedPage)
{
    TestWebKitAPI::HTTPServer server({
        { "/opener"_s, { "<a id='link' href='/pageA' target='_blank'>Open</a>"
            "<script>function clickLink() { document.getElementById('link').click(); }</script>"_s } },
        { "/pageA"_s, { "<a id='nextLink' href='/pageB'>Go to B</a>"
            "<script>function clickNextLink() { document.getElementById('nextLink').click(); }</script>"_s } },
        { "/pageB"_s, { "Page B"_s } },
    }, TestWebKitAPI::HTTPServer::Protocol::Http);

    RetainPtr openerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero]);
    [openerWebView configuration].preferences.javaScriptCanOpenWindowsAutomatically = YES;

    __block RetainPtr<TestWKWebView> popupWebView;
    __block bool popupCreated = false;
    RetainPtr navigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        popupWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        [popupWebView setNavigationDelegate:navigationDelegate.get()];
        popupCreated = true;
        return popupWebView.get();
    };
    [openerWebView setUIDelegate:uiDelegate.get()];

    RetainPtr openerNavigationDelegate = adoptNS([WKBackForwardNavigationDelegate new]);
    [openerWebView setNavigationDelegate:openerNavigationDelegate.get()];
    [openerWebView loadRequest:server.request("/opener"_s)];
    [openerNavigationDelegate waitForDidFinishNavigation];

    [openerWebView evaluateJavaScript:@"clickLink()" completionHandler:nil];
    TestWebKitAPI::Util::run(&popupCreated);
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_STREQ([[popupWebView stringByEvaluatingJavaScript:@"history.length"] UTF8String], "1");
    EXPECT_EQ([popupWebView backForwardList].backList.count, 0U);

    // User clicks a link on page A to navigate to page B.
    [popupWebView evaluateJavaScript:@"clickNextLink()" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_STREQ([[popupWebView stringByEvaluatingJavaScript:@"history.length"] UTF8String], "2");
    EXPECT_STREQ([popupWebView URL].absoluteString.UTF8String, server.request("/pageB"_s).URL.absoluteString.UTF8String);
    EXPECT_EQ([popupWebView backForwardList].backList.count, 1U);
    EXPECT_EQ([popupWebView backForwardList].forwardList.count, 0U);

    [popupWebView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_STREQ([popupWebView URL].absoluteString.UTF8String, server.request("/pageA"_s).URL.absoluteString.UTF8String);
}

@interface ItemAddedRecordingDelegate : NSObject <WKNavigationDelegatePrivate>
@end

@implementation ItemAddedRecordingDelegate {
@public
    NSUInteger _itemAddedCount;
    BOOL _lastAddedItemFlag;
    bool _didNavigate;
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    _didNavigate = true;
}

- (void)_webView:(WKWebView *)webView navigation:(WKNavigation *)navigation didSameDocumentNavigation:(_WKSameDocumentNavigationType)navigationType
{
    if (navigationType == _WKSameDocumentNavigationTypeSessionStatePush || navigationType == _WKSameDocumentNavigationTypeSessionStatePop)
        _didNavigate = true;
}

- (void)_webView:(WKWebView *)webView backForwardListItemAdded:(WKBackForwardListItem *)itemAdded removed:(NSArray<WKBackForwardListItem *> *)itemsRemoved
{
    ++_itemAddedCount;
    _lastAddedItemFlag = itemAdded._wasCreatedByJSWithoutUserInteraction;
}

@end

TEST(WKBackForwardList, ItemAddedDelegateObservesUserGestureFlagAtCallbackTime)
{
    // Before this change, we first added a HistoryItem to the session history and then updated it
    // as being "made by JS without user gesture" as a separate step.
    // After this change, items with that flag should be created with that flag and not updated later.
    //
    // The separate update was visible to API clients which was unintended, so this test makes sure
    // the updating doesn't happen.
    RetainPtr delegate = adoptNS([ItemAddedRecordingDelegate new]);
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView setNavigationDelegate:delegate.get()];

    RetainPtr url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url.get()]];
    TestWebKitAPI::Util::run(&delegate.get()->_didNavigate);

    // The initial load fired one callback for the first item (flag=NO). Reset to track the next.
    delegate.get()->_itemAddedCount = 0;
    delegate.get()->_lastAddedItemFlag = NO;
    delegate.get()->_didNavigate = false;

    [webView _evaluateJavaScriptWithoutUserGesture:@"location.hash = '#a';" completionHandler:nil];
    TestWebKitAPI::Util::run(&delegate.get()->_didNavigate);

    EXPECT_EQ(delegate.get()->_itemAddedCount, 1U);
    EXPECT_TRUE(delegate.get()->_lastAddedItemFlag);
}

static RetainPtr<WKWebView> webViewForCoalescingTests(BOOL useUIProcessForBackForwardItemLoading)
{
    RetainPtr config = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[config preferences] _setUseUIProcessForBackForwardItemLoading:useUIProcessForBackForwardItemLoading];
    return adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100) configuration:config.get()]);
}

static void runSynchronousBackForwardGoesNowhereTest(BOOL useUIProcessForBackForwardItemLoading)
{
    RetainPtr webView = webViewForCoalescingTests(useUIProcessForBackForwardItemLoading);
    RetainPtr delegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];
    __block unsigned finishCount = 0;
    [delegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        ++finishCount;
    }];
    auto waitForFinishCount = ^(unsigned target) {
        while (finishCount < target)
            TestWebKitAPI::Util::runFor(10_ms);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    waitForFinishCount(1);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    waitForFinishCount(2);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL3]]];
    waitForFinishCount(3);
    [webView goBack];
    waitForFinishCount(4);

    EXPECT_STREQ([[[[webView backForwardList] currentItem] URL] absoluteString].UTF8String, loadableURL2.UTF8String);
    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)1);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)1);

    finishCount = 0;
    __block bool jsDone = false;
    [webView _evaluateJavaScriptWithoutUserGesture:@"history.back(); history.forward();" completionHandler:^(id, NSError *) {
        jsDone = true;
    }];
    TestWebKitAPI::Util::run(&jsDone);
    TestWebKitAPI::Util::runFor(0.2_s);

    EXPECT_EQ(finishCount, 0u);
    EXPECT_STREQ([[[[webView backForwardList] currentItem] URL] absoluteString].UTF8String, loadableURL2.UTF8String);
    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)1);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)1);
}

static void runSynchronousBackBackTraversesByMinusTwoTest(BOOL useUIProcessForBackForwardItemLoading)
{
    RetainPtr webView = webViewForCoalescingTests(useUIProcessForBackForwardItemLoading);
    RetainPtr delegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];
    __block unsigned finishCount = 0;
    [delegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        ++finishCount;
    }];
    auto waitForFinishCount = ^(unsigned target) {
        while (finishCount < target)
            TestWebKitAPI::Util::runFor(10_ms);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    waitForFinishCount(1);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    waitForFinishCount(2);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL3]]];
    waitForFinishCount(3);

    finishCount = 0;
    [webView _evaluateJavaScriptWithoutUserGesture:@"history.back(); history.back();" completionHandler:nil];
    waitForFinishCount(1);
    TestWebKitAPI::Util::runFor(0.2_s);

    EXPECT_EQ(finishCount, 1u);
    EXPECT_STREQ([[[[webView backForwardList] currentItem] URL] absoluteString].UTF8String, loadableURL1.UTF8String);
    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)0);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)2);
}

static void runSynchronousForwardForwardTraversesByPlusTwoTest(BOOL useUIProcessForBackForwardItemLoading)
{
    RetainPtr webView = webViewForCoalescingTests(useUIProcessForBackForwardItemLoading);
    RetainPtr delegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];
    __block unsigned finishCount = 0;
    [delegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        ++finishCount;
    }];
    auto waitForFinishCount = ^(unsigned target) {
        while (finishCount < target)
            TestWebKitAPI::Util::runFor(10_ms);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    waitForFinishCount(1);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    waitForFinishCount(2);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL3]]];
    waitForFinishCount(3);
    [webView goBack];
    waitForFinishCount(4);
    [webView goBack];
    waitForFinishCount(5);

    EXPECT_STREQ([[[[webView backForwardList] currentItem] URL] absoluteString].UTF8String, loadableURL1.UTF8String);

    finishCount = 0;
    [webView _evaluateJavaScriptWithoutUserGesture:@"history.forward(); history.forward();" completionHandler:nil];
    waitForFinishCount(1);
    TestWebKitAPI::Util::runFor(0.2_s);

    EXPECT_EQ(finishCount, 1u);
    EXPECT_STREQ([[[[webView backForwardList] currentItem] URL] absoluteString].UTF8String, loadableURL3.UTF8String);
    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)2);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)0);
}

static void runHistoryGoZeroAfterPendingBackReloadsTest(BOOL useUIProcessForBackForwardItemLoading)
{
    RetainPtr webView = webViewForCoalescingTests(useUIProcessForBackForwardItemLoading);
    RetainPtr delegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];
    __block unsigned finishCount = 0;
    [delegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        ++finishCount;
    }];
    auto waitForFinishCount = ^(unsigned target) {
        while (finishCount < target)
            TestWebKitAPI::Util::runFor(10_ms);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    waitForFinishCount(1);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    waitForFinishCount(2);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL3]]];
    waitForFinishCount(3);

    finishCount = 0;
    __block bool jsDone = false;
    [webView _evaluateJavaScriptWithoutUserGesture:@"history.back(); history.go(0);" completionHandler:^(id, NSError *) {
        jsDone = true;
    }];
    TestWebKitAPI::Util::run(&jsDone);
    TestWebKitAPI::Util::runFor(0.5_s);

    // Pin observed behavior: spec-correct outcome would be a single reload (1).
    EXPECT_EQ(finishCount, 0u);
    EXPECT_STREQ([[[[webView backForwardList] currentItem] URL] absoluteString].UTF8String, loadableURL3.UTF8String);
    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)2);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)0);
}

static void runIframeAndMainFrameCoalesceGoesNowhereTest(BOOL useUIProcessForBackForwardItemLoading)
{
    RetainPtr webView = webViewForCoalescingTests(useUIProcessForBackForwardItemLoading);
    RetainPtr delegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];
    __block unsigned finishCount = 0;
    [delegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        ++finishCount;
    }];
    auto waitForFinishCount = ^(unsigned target) {
        while (finishCount < target)
            TestWebKitAPI::Util::runFor(10_ms);
    };

    NSString *iframeHostURL = @"data:text/html,%3Cbody%3Ehost%3Ciframe%20srcdoc%3D%22hi%22%3E%3C%2Fiframe%3E%3C%2Fbody%3E";

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    waitForFinishCount(1);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:iframeHostURL]]];
    waitForFinishCount(2);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL3]]];
    waitForFinishCount(3);
    [webView goBack];
    waitForFinishCount(4);

    EXPECT_STREQ([[[[webView backForwardList] currentItem] URL] absoluteString].UTF8String, iframeHostURL.UTF8String);

    finishCount = 0;
    __block bool jsDone = false;
    [webView _evaluateJavaScriptWithoutUserGesture:@"document.querySelector('iframe').contentWindow.history.back(); history.forward();" completionHandler:^(id, NSError *) {
        jsDone = true;
    }];
    TestWebKitAPI::Util::run(&jsDone);
    TestWebKitAPI::Util::runFor(0.2_s);

    EXPECT_EQ(finishCount, 0u);
    EXPECT_STREQ([[[[webView backForwardList] currentItem] URL] absoluteString].UTF8String, iframeHostURL.UTF8String);
    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)1);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)1);
}

static void runIframeBackThenPushStateAdjustsAggregatedTraversalTest(BOOL useUIProcessForBackForwardItemLoading)
{
    RetainPtr webView = webViewForCoalescingTests(useUIProcessForBackForwardItemLoading);
    RetainPtr delegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];
    __block unsigned finishCount = 0;
    [delegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        ++finishCount;
    }];
    auto waitForFinishCount = ^(unsigned target) {
        while (finishCount < target)
            TestWebKitAPI::Util::runFor(10_ms);
    };

    NSString *iframeHostURL = @"data:text/html,%3Cbody%3Ehost%3Ciframe%20srcdoc%3D%22hi%22%3E%3C%2Fiframe%3E%3C%2Fbody%3E";

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    waitForFinishCount(1);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:iframeHostURL]]];
    waitForFinishCount(2);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL3]]];
    waitForFinishCount(3);
    [webView goBack];
    waitForFinishCount(4);

    EXPECT_STREQ([[[[webView backForwardList] currentItem] URL] absoluteString].UTF8String, iframeHostURL.UTF8String);

    finishCount = 0;
    __block bool jsDone = false;
    [webView _evaluateJavaScriptWithoutUserGesture:@"document.querySelector('iframe').contentWindow.history.back(); document.querySelector('iframe').contentWindow.history.pushState(null, '', 'extra');" completionHandler:^(id, NSError *) {
        jsDone = true;
    }];
    TestWebKitAPI::Util::run(&jsDone);
    waitForFinishCount(1);
    TestWebKitAPI::Util::runFor(0.2_s);

    EXPECT_STREQ([[[[webView backForwardList] currentItem] URL] absoluteString].UTF8String, loadableURL1.UTF8String);
}

static void runTraversalInLaterTaskWaitsForPendingBackTest(NSString *laterTraversal, NSString *expectedURL, unsigned expectedBackCount)
{
    RetainPtr webView = webViewForCoalescingTests(YES);
    RetainPtr delegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];
    __block unsigned finishCount = 0;
    [delegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        ++finishCount;
    }];
    auto waitForFinishCount = ^(unsigned target) {
        while (finishCount < target)
            TestWebKitAPI::Util::runFor(10_ms);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL1]]];
    waitForFinishCount(1);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL2]]];
    waitForFinishCount(2);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:loadableURL3]]];
    waitForFinishCount(3);
    if (expectedBackCount) {
        [webView goBack];
        waitForFinishCount(4);
    }

    finishCount = 0;
    [webView _evaluateJavaScriptWithoutUserGesture:[NSString stringWithFormat:@"history.back(); setTimeout(() => %@, 0);", laterTraversal] completionHandler:nil];
    for (unsigned i = 0; i < 200 && finishCount < 2; ++i)
        TestWebKitAPI::Util::runFor(10_ms);
    TestWebKitAPI::Util::runFor(0.2_s);

    EXPECT_STREQ([[[[webView backForwardList] currentItem] URL] absoluteString].UTF8String, expectedURL.UTF8String);
    EXPECT_EQ([webView backForwardList].backList.count, expectedBackCount);
    EXPECT_EQ([webView backForwardList].forwardList.count, 2 - expectedBackCount);
}

TEST(WKBackForwardList, SynchronousBackForwardGoesNowhere)
{
    runSynchronousBackForwardGoesNowhereTest(NO);
}

TEST(WKBackForwardList, SynchronousBackForwardGoesNowhereWithUIProcessLoading)
{
    runSynchronousBackForwardGoesNowhereTest(YES);
}

TEST(WKBackForwardList, SynchronousBackBackTraversesByMinusTwo)
{
    runSynchronousBackBackTraversesByMinusTwoTest(NO);
}

TEST(WKBackForwardList, SynchronousBackBackTraversesByMinusTwoWithUIProcessLoading)
{
    runSynchronousBackBackTraversesByMinusTwoTest(YES);
}

TEST(WKBackForwardList, SynchronousForwardForwardTraversesByPlusTwo)
{
    runSynchronousForwardForwardTraversesByPlusTwoTest(NO);
}

TEST(WKBackForwardList, SynchronousForwardForwardTraversesByPlusTwoWithUIProcessLoading)
{
    runSynchronousForwardForwardTraversesByPlusTwoTest(YES);
}

TEST(WKBackForwardList, HistoryGoZeroAfterPendingBackReloads)
{
    runHistoryGoZeroAfterPendingBackReloadsTest(NO);
}

TEST(WKBackForwardList, HistoryGoZeroAfterPendingBackReloadsWithUIProcessLoading)
{
    runHistoryGoZeroAfterPendingBackReloadsTest(YES);
}

TEST(WKBackForwardList, IframeAndMainFrameCoalesceGoesNowhere)
{
    runIframeAndMainFrameCoalesceGoesNowhereTest(NO);
}

TEST(WKBackForwardList, IframeAndMainFrameCoalesceGoesNowhereWithUIProcessLoading)
{
    runIframeAndMainFrameCoalesceGoesNowhereTest(YES);
}

TEST(WKBackForwardList, IframeBackThenPushStateAdjustsAggregatedTraversal)
{
    runIframeBackThenPushStateAdjustsAggregatedTraversalTest(NO);
}

TEST(WKBackForwardList, IframeBackThenPushStateAdjustsAggregatedTraversalWithUIProcessLoading)
{
    runIframeBackThenPushStateAdjustsAggregatedTraversalTest(YES);
}

TEST(WKBackForwardList, BackInLaterTaskWaitsForPendingBackWithUIProcessLoading)
{
    runTraversalInLaterTaskWaitsForPendingBackTest(@"history.back()", loadableURL1, 0);
}

TEST(WKBackForwardList, ForwardInLaterTaskWaitsForPendingBackWithUIProcessLoading)
{
    runTraversalInLaterTaskWaitsForPendingBackTest(@"history.forward()", loadableURL2, 1);
}

#if ENABLE(IPC_TESTING_API)

static void enableIPCTestingAPI(WKWebViewConfiguration *configuration)
{
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"IPCTestingAPIEnabled"]) {
            [[configuration preferences] _setEnabled:YES forFeature:feature];
            break;
        }
    }
}

TEST(WKBackForwardList, BackForwardUpdateItemRejectsFileURL)
{
    TestWebKitAPI::HTTPServer server({
        { "/page"_s, { "<!DOCTYPE html><html><body>page</body></html>"_s } },
    }, TestWebKitAPI::HTTPServer::Protocol::Http);

    RetainPtr poolConfig = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    [poolConfig setProcessSwapsOnNavigation:YES];
    RetainPtr pool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:poolConfig.get()]);

    RetainPtr configA = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configA setProcessPool:pool.get()];
    enableIPCTestingAPI(configA.get());

    RetainPtr webViewA = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configA.get()]);
    [webViewA synchronouslyLoadRequest:server.request("/page"_s)];

    // B shares A's process via _relatedWebView.
    RetainPtr configB = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configB setProcessPool:pool.get()];
    configB.get()._relatedWebView = webViewA.get();
    enableIPCTestingAPI(configB.get());

    RetainPtr webViewB = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configB.get()]);
    [webViewB synchronouslyLoadRequest:server.request("/page"_s)];

    EXPECT_EQ([webViewA _webProcessIdentifier], [webViewB _webProcessIdentifier]);

    long long bPageID = [[webViewB stringByEvaluatingJavaScript:@"String(IPC.pageID)"] longLongValue];
    EXPECT_GT(bPageID, 0LL);

    // Using pushState on A, capture an `AddItem` IPC message for later use.
    [webViewA stringByEvaluatingJavaScript:
        @"(function() {"
        "    var addName = null, updateName = null;"
        "    var keys = Object.keys(IPC.messages);"
        "    for (var i = 0; i < keys.length; i++) {"
        "        if (keys[i].indexOf('BackForwardAddItem') !== -1 && keys[i].indexOf('InProcess') === -1)"
        "            addName = IPC.messages[keys[i]].name;"
        "        if (keys[i].indexOf('BackForwardUpdateItem') !== -1)"
        "            updateName = IPC.messages[keys[i]].name;"
        "    }"
        "    window._updateItemMsgName = updateName;"
        "    window._addBuf = null;"
        "    IPC.addOutgoingMessageListener('UI', function(msg) {"
        "        if (msg.name === addName && msg.buffer)"
        "            window._addBuf = new Uint8Array(msg.buffer.slice(0));"
        "    });"
        "    history.pushState({}, '', '?pad=' + 'X'.repeat(40));"
        "})()"
    ];
    int attempts = 0;
    while (![[webViewA stringByEvaluatingJavaScript:@"window._addBuf ? 'ok' : ''"] isEqualToString:@"ok"] && ++attempts < 50)
        TestWebKitAPI::Util::spinRunLoop(5);
    EXPECT_LT(attempts, 50);

    // Modify the captured buffer to carry a file:// URL, then send it as
    // BackForwardUpdateItem to page B's destination ID. B's handler
    // resolves A's item via the global itemForID map — the ownership
    // check (item->pageID() vs B's identifier) must reject it.
    NSString *attackJS = [NSString stringWithFormat:
        @"(function() {"
        "var HDR = 0x10;"
        "var args = new Uint8Array(window._addBuf.buffer.slice(HDR));"
        "var origURL = location.href;"
        "var targetBase = 'file:///etc/passwd';"
        "var padTarget = targetBase + '/'.repeat(Math.max(0, origURL.length - targetBase.length));"
        "if (padTarget.length !== origURL.length) return 'FAIL:len_mismatch';"
        "var oldBytes = new TextEncoder().encode(origURL);"
        "var newBytes = new TextEncoder().encode(padTarget);"
        "var count = 0;"
        "for (var i = 0; i <= args.length - oldBytes.length; i++) {"
        "    var match = true;"
        "    for (var j = 0; j < oldBytes.length; j++) {"
        "        if (args[i+j] !== oldBytes[j]) { match = false; break; }"
        "    }"
        "    if (match) {"
        "        args.set(newBytes, i);"
        "        count++;"
        "        i += oldBytes.length - 1;"
        "    }"
        "}"
        "if (!count) return 'FAIL:no_url_found';"
        "IPC.sendMessage('UI', %lld, window._updateItemMsgName, args);"
        "return 'sent:' + count;"
        "})()", bPageID
    ];
    NSString *attackResult = [webViewA stringByEvaluatingJavaScript:attackJS];
    EXPECT_TRUE([attackResult hasPrefix:@"sent:"]);

    for (int i = 0; i < 100; i++)
        TestWebKitAPI::Util::spinRunLoop();

    WKBackForwardList *list = [webViewA backForwardList];
    EXPECT_FALSE([list.currentItem.URL.absoluteString hasPrefix:@"file://"]);
    for (WKBackForwardListItem *item in list.backList)
        EXPECT_FALSE([item.URL.absoluteString hasPrefix:@"file://"]);
}

static constexpr auto forgedFileURLTestMainBytes = R"TESTRESOURCE(
<!DOCTYPE html>
<script src="coreipc.js"></script>
<script>
(async () => {
    if (typeof IPC !== 'object') {
        alert('FAIL: IPC testing API not available');
        return;
    }

    // Patch the shared coreipc.js: parseMarkable returns a flat value when present,
    // but serializeMarkable expects it wrapped in { optionalValue }. Make them agree
    // for the duration of this test.
    const origParseMarkable = ArgumentParser.parseMarkable;
    ArgumentParser.parseMarkable = function (buffer, position, innerType) {
        const [newPos, result] = origParseMarkable.call(this, buffer, position, innerType);
        if (result && typeof result === 'object' && Object.keys(result).length > 0 && !Object.hasOwn(result, 'optionalValue'))
            return [newPos, { optionalValue: result }];
        return [newPos, result];
    };

    const CoreIPC = new CoreIPCClass();

    // Fixups for FrameState round-tripping.
    function fixTypeInfo(ti) {
        for (const k in ti) {
            const v = ti[k];
            if (!Array.isArray(v)) continue;
            for (const f of v) {
                if (typeof f.type === 'string') {
                    if (f.type.startsWith('HashSet<') && f.type.includes(', IntHash')) {
                        const inner = f.type.slice('HashSet<'.length, -1).split(',')[0].trim();
                        f.type = 'HashSet<' + inner + '>';
                    }
                    f.type = f.type.replace(/std::monostate/g, 'std::nullptr_t');
                }
                if (f.variantTypes)
                    f.variantTypes = f.variantTypes.map(t => t === 'std::monostate' ? 'std::nullptr_t' : t);
            }
        }
    }
    fixTypeInfo(CoreIPC.typeInfo);
    try { fixTypeInfo(IPC.serializedTypeInfo); } catch (e) {}

    const origSerializeOptional = ArgumentSerializer.prototype.serializeOptional;
    ArgumentSerializer.prototype.serializeOptional = function (t, a) { return origSerializeOptional.call(this, t, a ?? {}); };
    const origSerializeMarkable = ArgumentSerializer.prototype.serializeMarkable;
    ArgumentSerializer.prototype.serializeMarkable = function (t, a) { return origSerializeMarkable.call(this, t, a ?? {}); };

    function fixNullVariants(o, depth = 0) {
        if (depth > 100) return o;
        if (o && typeof o === 'object') {
            if (o.variantType === 'std::nullptr_t' && o.variant === 'null') o.variant = null;
            for (const k in o) fixNullVariants(o[k], depth + 1);
        }
        return o;
    }

    // Capture a legitimate BackForwardAddItem IPC template via same-origin pushState.
    let bfTemplate = null;
    const BF_NAME = IPC.messages.WebBackForwardList_BackForwardAddItem.name;
    const tap = new IPCWireTap('UI', 'Outgoing');
    tap.tapAll((proc, dest, name, typed, parsed) => {
        if (name === BF_NAME && !bfTemplate)
            bfTemplate = parsed;
    });
    history.pushState({}, '', location.pathname + '?capture=1');
    for (let i = 0; i < 40 && !bfTemplate; i++)
        await new Promise(r => setTimeout(r, 25));
    if (!bfTemplate) {
        alert('FAIL: could not capture BackForwardAddItem template');
        return;
    }
    fixNullVariants(bfTemplate);

    // Our process identifier, extracted from the captured item's BackForwardItemIdentifier.
    const myProcId = bfTemplate.navigatedFrameState.itemID.optionalValue.processIdentifier;

    // Forge a BackForwardAddItem for a file:// URL this process has never visited.
    const forgedItemID = { object: 0x5a5a5a5an, processIdentifier: myProcId };
    const forgedFrameItemID = { object: 0x5b5b5b5bn, processIdentifier: myProcId };
    const fs = bfTemplate.navigatedFrameState;
    fs.urlString = 'file:///etc/forged-never-visited-by-this-process';
    fs.originalURLString = fs.urlString;
    fs.referrer = '';
    fs.target = { string: '' };
    fs.title = '';
    fs.frameID = { optionalValue: BigInt(IPC.frameID) };
    fs.itemID = { optionalValue: forgedItemID };
    fs.frameItemID = { optionalValue: forgedFrameItemID };
    fs.children = [];
    fs.stateObjectData = {};
    fs.httpBody = {};
    fs.sessionStateObject = {};
    fs.documentState = [];

    CoreIPC.UI.WebBackForwardList.BackForwardAddItem(IPC.webPageProxyID, bfTemplate);

    // Yield so the UI process can dispatch the (rejected) message.
    await new Promise(r => setTimeout(r, 100));

    // Synchronous probe: is the forged item in the back-forward list?
    let wasAdded = null;
    CoreIPC.UI.WebBackForwardList.BackForwardListContainsItem(IPC.webPageProxyID,
        { itemID: forgedItemID },
        (reply) => { wasAdded = reply.contains; });

    if (wasAdded === false)
        alert('PASS: forged file:// back-forward item was rejected by MESSAGE_CHECK');
    else
        alert('FAIL: forged file:// back-forward item leaked into the list (wasAdded=' + wasAdded + ')');
})().catch(e => alert('FAIL: ' + e + '\n' + (e && e.stack ? e.stack : '')));
</script>
)TESTRESOURCE"_s;

TEST(WKBackForwardList, ForgedFileURLItemIsRejected)
{
    RetainPtr coreIPCURL = [NSBundle.test_resourcesBundle URLForResource:@"coreipc" withExtension:@"js"];
    RetainPtr coreIPCData = [NSData dataWithContentsOfURL:coreIPCURL.get()];

    TestWebKitAPI::HTTPServer server({
        { "/"_s, { forgedFileURLTestMainBytes } },
        { "/coreipc.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, coreIPCData.get() } },
    });

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"IPCTestingAPIEnabled"]) {
            [[configuration preferences] _setEnabled:YES forFeature:feature];
            break;
        }
    }

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:configuration.get()]);
    [webView loadRequest:server.request("/"_s)];

    EXPECT_WK_STREQ([webView _test_waitForAlert], "PASS: forged file:// back-forward item was rejected by MESSAGE_CHECK");
}

#endif // ENABLE(IPC_TESTING_API)

static void runOversizedSubframeTargetSessionRestoreAndBackForwardTest(bool siteIsolationEnabled)
{
    StringBuilder longNameBuilder;
    for (unsigned i = 0; i < 4096; ++i)
        longNameBuilder.append('a');
    String longName = longNameBuilder.toString();

    String mainPageHTML = makeString(
        "<!DOCTYPE html><body><iframe id='sub' name='"_s, longName, "' src='/frame1'></iframe></body>"_s
    );
    TestWebKitAPI::HTTPServer server({
        { "/"_s, { mainPageHTML } },
        { "/frame1"_s, { "<!DOCTYPE html><body>frame1<script>window.addEventListener('pageshow', () => alert('frame1'));</script></body>"_s } },
        { "/frame2"_s, { "<!DOCTYPE html><body>frame2<script>window.addEventListener('pageshow', () => alert('frame2'));</script></body>"_s } },
    });

    auto makeConfiguration = [&] {
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration preferences] _setSiteIsolationEnabled:siteIsolationEnabled];
        return configuration;
    };

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:makeConfiguration().get()]);
    [webView loadRequest:server.request("/"_s)];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "frame1");

    [webView evaluateJavaScript:@"document.getElementById('sub').src = '/frame2'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "frame2");

    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"document.getElementById('sub').contentWindow.location.pathname"], "/frame2");
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"document.getElementById('sub').contentWindow.name.length"] unsignedIntValue], 4096u);

    RetainPtr sessionState = [webView _sessionState];
    ASSERT_NOT_NULL(sessionState.get());
    // Serialized session state must store the short SHA-256 digest rather than the raw 4 KiB frame name.
    EXPECT_LT([sessionState data].length, 4096u);

    // Restore into a fresh WKWebView (forcing name-based child FrameState lookup) and traverse back/forward.
    RetainPtr restoredView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:makeConfiguration().get()]);
    [restoredView _restoreSessionState:sessionState.get() andNavigate:YES];
    EXPECT_WK_STREQ([restoredView _test_waitForAlert], "frame2");

    EXPECT_WK_STREQ([restoredView stringByEvaluatingJavaScript:@"document.getElementById('sub').contentWindow.location.pathname"], "/frame2");
    EXPECT_EQ([[restoredView objectByEvaluatingJavaScript:@"document.getElementById('sub').contentWindow.name.length"] unsignedIntValue], 4096u);

    [restoredView goBack];
    EXPECT_WK_STREQ([restoredView _test_waitForAlert], "frame1");
    EXPECT_WK_STREQ([restoredView stringByEvaluatingJavaScript:@"document.getElementById('sub').contentWindow.location.pathname"], "/frame1");

    [restoredView goForward];
    EXPECT_WK_STREQ([restoredView _test_waitForAlert], "frame2");
    EXPECT_WK_STREQ([restoredView stringByEvaluatingJavaScript:@"document.getElementById('sub').contentWindow.location.pathname"], "/frame2");
}

TEST(WKBackForwardList, OversizedSubframeTargetSessionRestoreAndBackForward)
{
    runOversizedSubframeTargetSessionRestoreAndBackForwardTest(false);
}

TEST(WKBackForwardList, OversizedSubframeTargetSessionRestoreAndBackForwardWithSiteIsolation)
{
    runOversizedSubframeTargetSessionRestoreAndBackForwardTest(true);
}

TEST(WKBackForwardList, NormalizedHistoryItemTargetUTF8AndSurrogateBoundary)
{
    using WebCore::HistoryItem;

    // Targets up to maximumTargetLength pass through unchanged.
    Vector<Latin1Character> exactLimit(HistoryItem::maximumTargetLength, [](size_t) { return static_cast<Latin1Character>('x'); });
    String exactLimitString(exactLimit.span());
    EXPECT_EQ(HistoryItem::normalizedTarget(StringView { exactLimitString }), exactLimitString);

    // 8-bit Latin-1 and 16-bit UTF-16 representations of the same non-ASCII text must hash identically
    // across multiple 4 KiB UTF-8 conversion chunks (2050 * 2 UTF-8 bytes = 4100 > 4096).
    Vector<Latin1Character> latin1Chars(2050, [](size_t) { return static_cast<Latin1Character>(0xE9); });
    Vector<char16_t> utf16Chars(2050, [](size_t) { return static_cast<char16_t>(0x00E9); });
    String latin1String(latin1Chars.span());
    String utf16String(utf16Chars.span());
    ASSERT_TRUE(latin1String.is8Bit());
    ASSERT_FALSE(utf16String.is8Bit());
    String latin1Normalized = HistoryItem::normalizedTarget(StringView { latin1String });
    String utf16Normalized = HistoryItem::normalizedTarget(StringView { utf16String });
    EXPECT_EQ(latin1Normalized, utf16Normalized);
    EXPECT_TRUE(latin1Normalized.startsWith("<!--frame-hash:"_s));
    EXPECT_TRUE(latin1Normalized.endsWith("-->"_s));
    EXPECT_EQ(latin1Normalized.length(), 82u);
    EXPECT_EQ(HistoryItem::normalizedTarget(AtomString { utf16String }), AtomString { utf16Normalized });

    // A surrogate pair (U+1F680 -> 4 UTF-8 bytes) straddling the 4096-byte stack buffer boundary
    // must convert and hash deterministically without stalling, matching an independent SHA-256 of UTF-8.
    Vector<char16_t> boundaryChars(4095, [](size_t) { return u'a'; });
    boundaryChars.append(static_cast<char16_t>(0xD83D));
    boundaryChars.append(static_cast<char16_t>(0xDE80));
    boundaryChars.append(u'z');
    String boundaryString(boundaryChars.span());
    String boundaryNormalized = HistoryItem::normalizedTarget(StringView { boundaryString });
    EXPECT_TRUE(boundaryNormalized.startsWith("<!--frame-hash:"_s));
    EXPECT_EQ(boundaryNormalized.length(), 82u);
    EXPECT_NE(boundaryNormalized, latin1Normalized);

    RetainPtr boundaryUTF8 = [boundaryString.createNSString().get() dataUsingEncoding:NSUTF8StringEncoding];
    ASSERT_NOT_NULL(boundaryUTF8.get());
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(boundaryUTF8.get().bytes, static_cast<CC_LONG>(boundaryUTF8.get().length), digest);
    StringBuilder expectedBuilder;
    expectedBuilder.append("<!--frame-hash:"_s);
    for (unsigned char byte : digest)
        expectedBuilder.append(hex(byte, 2, WTF::Uppercase));
    expectedBuilder.append("-->"_s);
    EXPECT_EQ(boundaryNormalized, expectedBuilder.toString());

    // An unpaired surrogate must be replaced with U+FFFD and hash identically to an explicit U+FFFD.
    Vector<char16_t> unpairedChars(4095, [](size_t) { return u'a'; });
    unpairedChars.append(static_cast<char16_t>(0xD800));
    unpairedChars.append(u'z');
    Vector<char16_t> replacementChars(4095, [](size_t) { return u'a'; });
    replacementChars.append(static_cast<char16_t>(0xFFFD));
    replacementChars.append(u'z');
    EXPECT_EQ(
        HistoryItem::normalizedTarget(StringView { String(unpairedChars.span()) }),
        HistoryItem::normalizedTarget(StringView { String(replacementChars.span()) })
    );
}
