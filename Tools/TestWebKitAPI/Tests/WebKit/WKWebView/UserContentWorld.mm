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
#import <WebKit/WKFoundation.h>

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "TestURLSchemeHandler.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "UserContentWorldProtocol.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKUserContentControllerPrivate.h>
#import <WebKit/WKUserScriptPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WebKit.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKRemoteObjectInterface.h>
#import <WebKit/_WKRemoteObjectRegistry.h>
#import <WebKit/_WKUserContentWorld.h>
#import <WebKit/_WKUserStyleSheet.h>
#import <wtf/RetainPtr.h>

TEST(ContentWorld, NormalWorld)
{
    RetainPtr<WKUserScript> basicUserScript = adoptNS([[WKUserScript alloc] initWithSource:@"" injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]);
    EXPECT_NE([basicUserScript _userContentWorld], [_WKUserContentWorld normalWorld]);
    EXPECT_WK_STREQ([basicUserScript _userContentWorld].name, [_WKUserContentWorld normalWorld].name);
    EXPECT_NULL([basicUserScript _userContentWorld].name);
}

TEST(ContentWorld, NormalWorldUserScript)
{
    RetainPtr<WKWebViewConfiguration> configuration = adoptNS([[WKWebViewConfiguration alloc] init]);

    RetainPtr<WKUserScript> userScript = adoptNS([[WKUserScript alloc] initWithSource:@"window.setFromUserScript = true;" injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]);
    [[configuration userContentController] addUserScript:userScript.get()];

    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView loadHTMLString:@"<body style='background-color: red;'></body>" baseURL:nil];
    [webView _test_waitForDidFinishNavigation];

    __block bool isDone = false;
    [webView evaluateJavaScript:@"window.setFromUserScript ? 'variable accessible' : 'variable inaccessible';" completionHandler:^(id result, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([result isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(result, @"variable accessible");

        isDone = true;
    }];

    isDone = false;
    TestWebKitAPI::Util::run(&isDone);
}

TEST(ContentWorld, IsolatedWorld)
{
    RetainPtr<WKContentWorld> isolatedWorld = [WKContentWorld worldWithName:@"TestWorld"];
    EXPECT_WK_STREQ([isolatedWorld name], @"TestWorld");

    RetainPtr<WKUserScript> userScript = adoptNS([[WKUserScript alloc] _initWithSource:@"" injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES includeMatchPatternStrings:@[] excludeMatchPatternStrings:@[] associatedURL:nil contentWorld:isolatedWorld.get() deferRunningUntilNotification:NO]);
    EXPECT_EQ([userScript _contentWorld], isolatedWorld.get());
    EXPECT_WK_STREQ([userScript _userContentWorld].name, [isolatedWorld name]);
}

TEST(ContentWorld, IsolatedWorldUserScript)
{
    RetainPtr<WKWebViewConfiguration> configuration = adoptNS([[WKWebViewConfiguration alloc] init]);

    RetainPtr<WKContentWorld> isolatedWorld = [WKContentWorld worldWithName:@"TestWorld"];
    RetainPtr<WKUserScript> userScript = adoptNS([[WKUserScript alloc] _initWithSource:@"window.setFromUserScript = true;" injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES includeMatchPatternStrings:@[] excludeMatchPatternStrings:@[] associatedURL:nil contentWorld:isolatedWorld.get() deferRunningUntilNotification:NO]);
    [[configuration userContentController] addUserScript:userScript.get()];

    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView loadHTMLString:@"<body style='background-color: red;'></body>" baseURL:nil];
    [webView _test_waitForDidFinishNavigation];

    __block bool isDone = false;
    [webView evaluateJavaScript:@"window.setFromUserScript ? 'variable accessible' : 'variable inaccessible';" completionHandler:^(id result, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([result isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(result, @"variable inaccessible");

        isDone = true;
    }];

    isDone = false;
    TestWebKitAPI::Util::run(&isDone);
}

static bool didObserveNormalWorld;
static bool didObserveWorldWithName;
static bool didObserveMainFrame;
static bool didObserveSubframe;
static Vector<String> observedWorldNames;
static bool didClearWindowObjectForNormalWorld;
static Vector<String> worldNamesWithClearedWindowObject;

static void resetUserContentWorldObservations()
{
    didObserveNormalWorld = false;
    didObserveWorldWithName = false;
    didObserveMainFrame = false;
    didObserveSubframe = false;
    observedWorldNames.clear();
    didClearWindowObjectForNormalWorld = false;
    worldNamesWithClearedWindowObject.clear();
}

@interface UserContentWorldRemoteObject : NSObject <UserContentWorldProtocol>
@end

@implementation UserContentWorldRemoteObject

- (void)didObserveNormalWorld
{
    didObserveNormalWorld = true;
}

- (void)didObserveMainFrame
{
    didObserveMainFrame = true;
}

- (void)didObserveSubframe
{
    didObserveSubframe = true;
}

- (void)didObserveWorldWithName:(NSString *)name
{
    observedWorldNames.append(name);
    didObserveWorldWithName = true;
}

- (void)didClearWindowObjectForNormalWorld
{
    didClearWindowObjectForNormalWorld = true;
}

- (void)didClearWindowObjectForWorldWithName:(NSString *)name
{
    worldNamesWithClearedWindowObject.append(name);
}

@end

TEST(UserContentWorld, IsolatedWorldPlugIn)
{
    resetUserContentWorldObservations();

    NSString * const testPlugInClassName = @"UserContentWorldPlugIn";

    RetainPtr<WKWebViewConfiguration> configuration = retainPtr([WKWebViewConfiguration _test_configurationWithTestPlugInClassName:testPlugInClassName]);
    
    RetainPtr<WKContentWorld> isolatedWorld = [WKContentWorld worldWithName:@"TestWorld"];
    RetainPtr<WKUserScript> userScript = adoptNS([[WKUserScript alloc] _initWithSource:@"window.setFromUserScript = true;" injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES includeMatchPatternStrings:@[] excludeMatchPatternStrings:@[] associatedURL:nil contentWorld:isolatedWorld.get() deferRunningUntilNotification:NO]);
    [[configuration userContentController] addUserScript:userScript.get()];
    RetainPtr<TestURLSchemeHandler> schemeHandler = adoptNS([[TestURLSchemeHandler alloc] init]);
    [configuration setURLSchemeHandler:schemeHandler.get() forURLScheme:@"testscheme"];

    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr<UserContentWorldRemoteObject> object = adoptNS([[UserContentWorldRemoteObject alloc] init]);
    _WKRemoteObjectInterface *interface = [_WKRemoteObjectInterface remoteObjectInterfaceWithProtocol:@protocol(UserContentWorldProtocol)];
    [[webView _remoteObjectRegistry] registerExportedObject:object.get() interface:interface];

    schemeHandler.get().startURLSchemeTaskHandler = ^(WKWebView *, id <WKURLSchemeTask> task) {
        NSString *body;
        if ([task.request.URL.path isEqualToString:@"/mainresource"])
            body = @"<body style='background-color: red;'><iframe src='/iframesrc'></iframe></body>";
        else {
            EXPECT_WK_STREQ(task.request.URL.path, "/iframesrc");
            body = @"iframe content";
        }
        [task didReceiveResponse:adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"text/html" expectedContentLength:body.length textEncodingName:nil]).get()];
        [task didReceiveData:[body dataUsingEncoding:NSUTF8StringEncoding]];
        [task didFinish];
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"testscheme:///mainresource"]]];

    TestWebKitAPI::Util::run(&didObserveNormalWorld);
    TestWebKitAPI::Util::run(&didObserveWorldWithName);
    TestWebKitAPI::Util::run(&didObserveMainFrame);
    TestWebKitAPI::Util::run(&didObserveSubframe);

    EXPECT_FALSE(observedWorldNames.isEmpty());
    for (const auto& name : observedWorldNames)
        EXPECT_WK_STREQ(@"TestWorld", name);
}

static Vector<String> userContentWorldReceivedMessages;

@interface UserContentWorldMessageHandler : NSObject <WKScriptMessageHandler>
@end

@implementation UserContentWorldMessageHandler

- (void)userContentController:(WKUserContentController *)userContentController didReceiveScriptMessage:(WKScriptMessage *)message
{
    userContentWorldReceivedMessages.append(String((NSString*)message.body));
}

@end

TEST(UserContentWorld, DefaultClientWorldMessageEvent)
{
    RetainPtr handler = adoptNS([[UserContentWorldMessageHandler alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
    [[configuration userContentController] addUserScript:[[WKUserScript alloc] initWithSource:
        @"window.addEventListener('message', function(message) { console.error(message.data); });"
        injectionTime:WKUserScriptInjectionTimeAtDocumentStart
        forMainFrameOnly:NO
        inContentWorld:WKContentWorld.defaultClientWorld]];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100)  configuration:configuration.get() addToWindow:NO]);
    [webView synchronouslyLoadTestPageNamed:@"postMessage-various-types"];
    while (userContentWorldReceivedMessages.size() != 4)
        TestWebKitAPI::Util::spinRunLoop();
    EXPECT_WK_STREQ(@"Object: Object", userContentWorldReceivedMessages[0]);
    EXPECT_WK_STREQ(@"ArrayBuffer: ArrayBuffer", userContentWorldReceivedMessages[1]);
    EXPECT_WK_STREQ(@"OffscreenCanvas: OffscreenCanvas", userContentWorldReceivedMessages[2]);
    EXPECT_WK_STREQ(@"MessagePort: MessagePort", userContentWorldReceivedMessages[3]);
}

static RetainPtr<TestWKWebView> createWebViewObservingContentWorlds(UserContentWorldRemoteObject *observer)
{
    RetainPtr configuration = retainPtr([WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"UserContentWorldPlugIn"]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:NO]);
    [[webView _remoteObjectRegistry] registerExportedObject:observer interface:[_WKRemoteObjectInterface remoteObjectInterfaceWithProtocol:@protocol(UserContentWorldProtocol)]];
    return webView;
}

// Evaluates in a world that nothing retains, then waits until the web process has handled the world's deallocation.
static void evaluateInUnretainedWorld(TestWKWebView *webView, NSString *worldName, NSString *script, NSString *expectedResult)
{
    __block bool done = false;
    @autoreleasepool {
        [webView evaluateJavaScript:script inFrame:nil inContentWorld:[WKContentWorld worldWithName:worldName] completionHandler:^(id result, NSError *error) {
            EXPECT_NULL(error);
            EXPECT_WK_STREQ(expectedResult, [result description]);
            done = true;
        }];
    }
    TestWebKitAPI::Util::run(&done);

    // The ContentWorldDestroyed message was sent before this one.
    [webView objectByEvaluatingJavaScript:@"0"];
}

TEST(UserContentWorld, UnretainedWorldDoesNotAccumulateOnNavigation)
{
    resetUserContentWorldObservations();

    RetainPtr observer = adoptNS([[UserContentWorldRemoteObject alloc] init]);
    RetainPtr webView = createWebViewObservingContentWorlds(observer.get());

    [webView synchronouslyLoadHTMLString:@"<body>page 1</body>"];
    [webView objectByEvaluatingJavaScript:@"1"];

    // Each evaluation gets a new world, since the previous one was deallocated.
    for (int i = 0; i < 3; ++i)
        evaluateInUnretainedWorld(webView.get(), @"TransientWorld", @"window.transientState = (window.transientState || 0) + 1; window.transientState;", @"1");

    resetUserContentWorldObservations();
    [webView synchronouslyLoadHTMLString:@"<body>page 2</body>"];
    [webView objectByEvaluatingJavaScript:@"2"];

    // didClearWindowObjectForFrame is only sent for worlds that still have a JSWindowProxy on the frame,
    // so this does not depend on when the deallocated worlds are garbage collected.
    TestWebKitAPI::Util::run(&didClearWindowObjectForNormalWorld);
    EXPECT_TRUE(worldNamesWithClearedWindowObject.isEmpty());

    // A deallocated world is no longer announced, even before it is garbage collected.
    EXPECT_FALSE(didObserveWorldWithName);
}

TEST(UserContentWorld, UnretainedWorldKeepsEventListenersUntilNavigation)
{
    resetUserContentWorldObservations();

    RetainPtr observer = adoptNS([[UserContentWorldRemoteObject alloc] init]);
    RetainPtr webView = createWebViewObservingContentWorlds(observer.get());

    [webView synchronouslyLoadHTMLString:@"<body>page 1</body>"];
    [webView objectByEvaluatingJavaScript:@"1"];

    evaluateInUnretainedWorld(webView.get(), @"ListenerWorld", @"window.marker = true; document.addEventListener('ping', () => { document.body.dataset.pings = Number(document.body.dataset.pings || 0) + 1; }); 'registered'", @"registered");

    // A world with the same name is a new world, so the first one was deallocated.
    evaluateInUnretainedWorld(webView.get(), @"ListenerWorld", @"typeof window.marker", @"undefined");

    // The deallocated world's listener keeps working on the document it was added to.
    EXPECT_WK_STREQ(@"1", [webView stringByEvaluatingJavaScript:@"document.dispatchEvent(new Event('ping')); String(document.body.dataset.pings)"]);
    EXPECT_WK_STREQ(@"2", [webView stringByEvaluatingJavaScript:@"document.dispatchEvent(new Event('ping')); String(document.body.dataset.pings)"]);

    resetUserContentWorldObservations();
    [webView synchronouslyLoadHTMLString:@"<body>page 2</body>"];
    [webView objectByEvaluatingJavaScript:@"2"];

    // Navigating destroys the deallocated world's JSWindowProxy instead of moving it to the new document.
    TestWebKitAPI::Util::run(&didClearWindowObjectForNormalWorld);
    EXPECT_TRUE(worldNamesWithClearedWindowObject.isEmpty());
    EXPECT_FALSE(didObserveWorldWithName);
}

TEST(UserContentWorld, UnretainedWorldTimerDoesNotRecreateWorld)
{
    resetUserContentWorldObservations();

    RetainPtr observer = adoptNS([[UserContentWorldRemoteObject alloc] init]);
    RetainPtr webView = createWebViewObservingContentWorlds(observer.get());

    [webView synchronouslyLoadHTMLString:@"<body></body>"];

    evaluateInUnretainedWorld(webView.get(), @"TimerWorld", @"setInterval(() => { document.body.dataset.ticks = Number(document.body.dataset.ticks || 0) + 1; }, 10); 'scheduled'", @"scheduled");
    resetUserContentWorldObservations();

    // The world was deallocated, so its interval stops running instead of giving the world a new JSWindowProxy.
    RetainPtr<NSString> ticks = [webView stringByEvaluatingJavaScript:@"String(document.body.dataset.ticks)"];
    __block bool done = false;
    [webView callAsyncJavaScript:@"await new Promise(resolve => setTimeout(resolve, 100)); return String(document.body.dataset.ticks);" arguments:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_WK_STREQ(ticks.get(), result);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    EXPECT_TRUE(worldNamesWithClearedWindowObject.isEmpty());
}

TEST(UserContentWorld, UnretainedWorldSurvivesAsyncEvaluation)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:NO]);
    [webView synchronouslyLoadHTMLString:@"<body></body>"];

    __block bool done = false;
    @autoreleasepool {
        [webView callAsyncJavaScript:@"window.asyncMarker = 'alive'; await new Promise(resolve => setTimeout(resolve, 50)); return window.asyncMarker;" arguments:nil inFrame:nil inContentWorld:[WKContentWorld worldWithName:@"TransientAsyncWorld"] completionHandler:^(id result, NSError *error) {
            EXPECT_NULL(error);
            EXPECT_TRUE([result isKindOfClass:[NSString class]]);
            EXPECT_WK_STREQ(result, @"alive");
            done = true;
        }];
    }
    TestWebKitAPI::Util::run(&done);

    // Once the async evaluation has completed and the unretained world has been deallocated,
    // a new lookup with the same name creates a fresh world without the previous state.
    done = false;
    @autoreleasepool {
        [webView evaluateJavaScript:@"typeof window.asyncMarker" inFrame:nil inContentWorld:[WKContentWorld worldWithName:@"TransientAsyncWorld"] completionHandler:^(id result, NSError *error) {
            EXPECT_NULL(error);
            EXPECT_TRUE([result isKindOfClass:[NSString class]]);
            EXPECT_WK_STREQ(result, @"undefined");
            done = true;
        }];
    }
    TestWebKitAPI::Util::run(&done);
}
