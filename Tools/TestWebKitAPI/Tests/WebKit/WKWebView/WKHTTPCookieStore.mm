/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKFoundation.h>
#import <WebKit/WKHTTPCookieStorePrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKAutomationSession.h>
#import <WebKit/_WKAutomationSessionConfiguration.h>
#import <WebKit/_WKAutomationSessionPrivateForTesting.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <wtf/BlockPtr.h>
#import <wtf/ProcessPrivilege.h>
#import <wtf/RetainPtr.h>
#import <wtf/Seconds.h>
#import <wtf/StdLibExtras.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/WTFString.h>

static bool gotFlag;
static uint64_t observerCallbacks;
static RetainPtr<WKHTTPCookieStore> globalCookieStore;

@interface CookieObserver : NSObject<WKHTTPCookieStoreObserver>
- (void)cookiesDidChangeInCookieStore:(WKHTTPCookieStore *)cookieStore;
@end

@implementation CookieObserver

- (void)cookiesDidChangeInCookieStore:(WKHTTPCookieStore *)cookieStore
{
    ASSERT_EQ(cookieStore, globalCookieStore.get());
    ++observerCallbacks;
}

@end

@interface EmptyCookieObserver : NSObject<WKHTTPCookieStoreObserver>
@end

@implementation EmptyCookieObserver
@end

static void runTestWithWebsiteDataStore(WKWebsiteDataStore* dataStore)
{
    observerCallbacks = 0;

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().websiteDataStore = dataStore;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView loadHTMLString:@"Oh hello" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    [dataStore removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:[] {
        gotFlag = true;
    }];

    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    // Triggering removeData when we don't have plugin data to remove should not trigger the plugin process to launch.
    id pool = [WKProcessPool _sharedProcessPool];
    EXPECT_EQ([pool _pluginProcessCount], static_cast<size_t>(0));

    globalCookieStore = dataStore.httpCookieStore;
    RetainPtr<CookieObserver> observer1 = adoptNS([[CookieObserver alloc] init]);
    RetainPtr<CookieObserver> observer2 = adoptNS([[CookieObserver alloc] init]);
    [globalCookieStore addObserver:observer1.get()];
    [globalCookieStore addObserver:observer2.get()];

    RetainPtr<NSArray<NSHTTPCookie *>> cookies;
    [globalCookieStore getAllCookies:[&](NSArray<NSHTTPCookie *> *nsCookies) {
        cookies = nsCookies;
        gotFlag = true;
    }];

    TestWebKitAPI::Util::run(&gotFlag);

    ASSERT_EQ([cookies count], 0u);

    gotFlag = false;

    RetainPtr<NSHTTPCookie> cookie1 = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"CookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @".www.webkit.org",
        NSHTTPCookieSecure: @"TRUE",
        NSHTTPCookieDiscard: @"TRUE",
        NSHTTPCookieMaximumAge: @"10000",
    }];

    RetainPtr<NSHTTPCookie> cookie2 = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/path",
        NSHTTPCookieName: @"OtherCookieName",
        NSHTTPCookieValue: @"OtherCookieValue",
        NSHTTPCookieDomain: @".www.w3c.org",
        NSHTTPCookieMaximumAge: @"10000",
    }];

    [globalCookieStore setCookie:cookie1.get() completionHandler:[](){
        gotFlag = true;
    }];

    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    [globalCookieStore setCookie:cookie2.get() completionHandler:[](){
        gotFlag = true;
    }];

    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    [globalCookieStore getAllCookies:[&](NSArray<NSHTTPCookie *> *nsCookies) {
        cookies = nsCookies;
        gotFlag = true;
    }];

    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    ASSERT_EQ([cookies count], 2u);
    while (observerCallbacks != 4u)
        TestWebKitAPI::Util::spinRunLoop();

    for (NSHTTPCookie *cookie : cookies.get()) {
        if ([cookie.name isEqual:@"CookieName"]) {
            ASSERT_TRUE([cookie1.get().path isEqualToString:cookie.path]);
            ASSERT_TRUE([cookie1.get().value isEqualToString:cookie.value]);
            ASSERT_TRUE([cookie1.get().domain isEqualToString:cookie.domain]);
            ASSERT_TRUE(cookie.secure);
            ASSERT_TRUE(cookie.sessionOnly);
        } else {
            ASSERT_TRUE([cookie2.get().path isEqualToString:cookie.path]);
            ASSERT_TRUE([cookie2.get().value isEqualToString:cookie.value]);
            ASSERT_TRUE([cookie2.get().name isEqualToString:cookie.name]);
            ASSERT_TRUE([cookie2.get().domain isEqualToString:cookie.domain]);
            ASSERT_FALSE(cookie.secure);
            ASSERT_FALSE(cookie.sessionOnly);
        }
    }

    [globalCookieStore deleteCookie:cookie2.get() completionHandler:[](){
        gotFlag = true;
    }];

    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    [globalCookieStore getAllCookies:[&](NSArray<NSHTTPCookie *> *nsCookies) {
        cookies = nsCookies;
        gotFlag = true;
    }];

    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    ASSERT_EQ([cookies count], 1u);
    while (observerCallbacks != 6u)
        TestWebKitAPI::Util::spinRunLoop();

    for (NSHTTPCookie *cookie : cookies.get()) {
        ASSERT_TRUE([cookie1.get().path isEqualToString:cookie.path]);
        ASSERT_TRUE([cookie1.get().value isEqualToString:cookie.value]);
        ASSERT_TRUE([cookie1.get().domain isEqualToString:cookie.domain]);
        ASSERT_TRUE(cookie.secure);
        ASSERT_TRUE(cookie.sessionOnly);
    }

    [globalCookieStore removeObserver:observer1.get()];
    [globalCookieStore removeObserver:observer2.get()];
}

TEST(WKHTTPCookieStore, Basic)
{
    runTestWithWebsiteDataStore([WKWebsiteDataStore defaultDataStore]);
}

TEST(WKHTTPCookieStore, ProcessPrivilege)
{
    // Make sure UI process has no privilege at the beginning.
    WTF::setProcessPrivileges({ });

    [[WKWebsiteDataStore defaultDataStore] removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:[] {
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    globalCookieStore = [[WKWebsiteDataStore defaultDataStore] httpCookieStore];

    RetainPtr<NSHTTPCookie> cookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"Cookie",
        NSHTTPCookieValue: @"Value",
        NSHTTPCookieDomain: @".www.webkit.org",
    }];

    [globalCookieStore setCookie:cookie.get() completionHandler:[]() {
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;


    [globalCookieStore getAllCookies:^(NSArray<NSHTTPCookie *>*cookies) {
        ASSERT_EQ(1u, cookies.count);
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;
}

TEST(WKHTTPCookieStore, HttpOnly)
{
    WKWebsiteDataStore* dataStore = [WKWebsiteDataStore defaultDataStore];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().websiteDataStore = dataStore;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    [dataStore removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:[] {
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    globalCookieStore = dataStore.httpCookieStore;

    RetainPtr<NSArray<NSHTTPCookie *>> cookies;
    [globalCookieStore getAllCookies:[&](NSArray<NSHTTPCookie *> *nsCookies) {
        cookies = nsCookies;
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;
    ASSERT_EQ([cookies count], 0u);

    RetainPtr cookieProperties = adoptNS([[NSMutableDictionary alloc] init]);
    [cookieProperties setObject:@"cookieName" forKey:NSHTTPCookieName];
    [cookieProperties setObject:@"cookieValue" forKey:NSHTTPCookieValue];
    [cookieProperties setObject:@".www.webkit.org" forKey:NSHTTPCookieDomain];
    [cookieProperties setObject:@"/path" forKey:NSHTTPCookiePath];
    [cookieProperties setObject:@YES forKey:@"HttpOnly"];
    RetainPtr<NSHTTPCookie> httpOnlyCookie = [NSHTTPCookie cookieWithProperties:cookieProperties.get()];
    [cookieProperties setObject:@"cookieValue2" forKey:NSHTTPCookieValue];
    RetainPtr<NSHTTPCookie> httpOnlyCookie2 = [NSHTTPCookie cookieWithProperties:cookieProperties.get()];
    [cookieProperties removeObjectForKey:@"HttpOnly"];
    RetainPtr<NSHTTPCookie> notHttpOnlyCookie = [NSHTTPCookie cookieWithProperties:cookieProperties.get()];

    EXPECT_TRUE(httpOnlyCookie.get().HTTPOnly);
    EXPECT_FALSE(notHttpOnlyCookie.get().HTTPOnly);

    // Setting httpOnlyCookie should succeed.
    [globalCookieStore setCookie:httpOnlyCookie.get() completionHandler:[]() {
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    // Setting httpOnlyCookie2 should succeed.
    [globalCookieStore setCookie:httpOnlyCookie2.get() completionHandler:[]() {
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    [globalCookieStore getAllCookies:[&](NSArray<NSHTTPCookie *> *nsCookies) {
        cookies = nsCookies;
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;
    ASSERT_EQ([cookies count], 1u);
    EXPECT_TRUE([[[cookies objectAtIndex:0] value] isEqual:@"cookieValue2"]);

    // Setting notHttpOnlyCookie should fail because we cannot overwrite HTTPOnly property using public API.
    [globalCookieStore setCookie:notHttpOnlyCookie.get() completionHandler:[]() {
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    [globalCookieStore getAllCookies:[&](NSArray<NSHTTPCookie *> *nsCookies) {
        cookies = nsCookies;
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;
    ASSERT_EQ([cookies count], 1u);
    EXPECT_TRUE([[cookies objectAtIndex:0] isHTTPOnly]);

    // Deleting notHttpOnlyCookie should fail because the cookie stored is HTTPOnly.
    [globalCookieStore deleteCookie:notHttpOnlyCookie.get() completionHandler:[]() {
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    [globalCookieStore getAllCookies:[&](NSArray<NSHTTPCookie *> *nsCookies) {
        cookies = nsCookies;
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;
    ASSERT_EQ([cookies count], 1u);

    // Deleting httpOnlyCookie should succeed. 
    [globalCookieStore deleteCookie:httpOnlyCookie.get() completionHandler:[]() {
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    [globalCookieStore getAllCookies:[&](NSArray<NSHTTPCookie *> *nsCookies) {
        cookies = nsCookies;
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;
    ASSERT_EQ([cookies count], 0u);
}

// FIXME: Would be good to enable this test for watchOS and tvOS.
#if !PLATFORM(WATCHOS) && !PLATFORM(APPLETV)
TEST(WKHTTPCookieStore, CreationTime)
{   
    auto dataStore = [WKWebsiteDataStore defaultDataStore];
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().websiteDataStore = dataStore;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    [dataStore removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:[] {
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    globalCookieStore = dataStore.httpCookieStore;

    RetainPtr cookieProperties = adoptNS([[NSMutableDictionary alloc] init]);
    [cookieProperties setObject:@"cookieName" forKey:NSHTTPCookieName];
    [cookieProperties setObject:@"cookieValue" forKey:NSHTTPCookieValue];
    [cookieProperties setObject:@".www.webkit.org" forKey:NSHTTPCookieDomain];
    [cookieProperties setObject:@"/path" forKey:NSHTTPCookiePath];
    RetainPtr<NSNumber> creationTime = @(100000);
    [cookieProperties setObject:creationTime.get() forKey:@"Created"];
    RetainPtr<NSHTTPCookie> cookie = [NSHTTPCookie cookieWithProperties:cookieProperties.get()];

    [globalCookieStore setCookie:cookie.get() completionHandler:[]() {
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    [globalCookieStore getAllCookies:[&](NSArray<NSHTTPCookie *> *cookies) {
        ASSERT_EQ(1u, cookies.count);
        NSNumber* createdTime = [cookies objectAtIndex:0].properties[@"Created"];
        EXPECT_TRUE([creationTime.get() isEqual:createdTime]);
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;

    sleep(1_s);

    [globalCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
        ASSERT_EQ(1u, cookies.count);
        NSNumber* createdTime = [cookies objectAtIndex:0].properties[@"Created"];
        EXPECT_TRUE([creationTime.get() isEqual:createdTime]);
        gotFlag = true;
    }];
    TestWebKitAPI::Util::run(&gotFlag);
    gotFlag = false;
}
#endif

TEST(WebKit, CookieObserverCrash)
{
    RetainPtr<WKWebsiteDataStore> nonPersistentDataStore;
    @autoreleasepool {
        nonPersistentDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    }

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().websiteDataStore = nonPersistentDataStore.get();

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView loadHTMLString:@"Oh hello" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    globalCookieStore = nonPersistentDataStore.get().httpCookieStore;
    RetainPtr<CookieObserver> observer = adoptNS([[CookieObserver alloc] init]);
    [globalCookieStore addObserver:observer.get()];

    [globalCookieStore getAllCookies:[](NSArray<NSHTTPCookie *> *) {
        gotFlag = true;
    }];

    TestWebKitAPI::Util::run(&gotFlag);
}

static void clearCookies(WKWebsiteDataStore *dataStore)
{
    __block bool deleted = false;
    [dataStore removeDataOfTypes:[NSSet setWithObject:WKWebsiteDataTypeCookies] modifiedSince:[NSDate distantPast] completionHandler:^{
        deleted = true;
    }];
    TestWebKitAPI::Util::run(&deleted);
}

TEST(WKHTTPCookieStore, ObserveCookiesReceivedFromHTTP)
{
    TestWebKitAPI::HTTPServer server({{ "/"_s, {{{ "Set-Cookie"_s, "testkey=testvalue"_s }}, "hello"_s }}});

    auto runTest = [&] (WKWebsiteDataStore *dataStore) {
        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        configuration.get().websiteDataStore = dataStore;
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
        RetainPtr observer = adoptNS([CookieObserver new]);
        globalCookieStore = webView.get().configuration.websiteDataStore.httpCookieStore;
        clearCookies(dataStore);
        [globalCookieStore addObserver:observer.get()];

        // Also observing with an EmptyCookieObserver tests whether or
        // not WebKit makes an unrecognized selector call
        RetainPtr emptyCookieObserver = adoptNS([EmptyCookieObserver new]);
        [globalCookieStore addObserver:emptyCookieObserver.get()];

        observerCallbacks = 0;
        [webView loadRequest:server.request()];
        [webView _test_waitForDidFinishNavigation];
        while (!observerCallbacks)
            TestWebKitAPI::Util::spinRunLoop();
        __block bool gotCookie = false;
        [globalCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
            RELEASE_ASSERT(cookies.count == 1u);
            EXPECT_WK_STREQ(cookies[0].name, "testkey");
            EXPECT_WK_STREQ(cookies[0].value, "testvalue");
            gotCookie = true;
        }];
        TestWebKitAPI::Util::run(&gotCookie);
        EXPECT_EQ(observerCallbacks, 1u);
    };

    runTest([WKWebsiteDataStore defaultDataStore]);
    runTest([WKWebsiteDataStore nonPersistentDataStore]);
}

static bool cookieStoreFinished;

@interface CookieUIDelegate : NSObject <WKUIDelegate>
@end

@implementation CookieUIDelegate
- (void)webView:(WKWebView *)webView runJavaScriptAlertPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(void))completionHandler
{
    EXPECT_STREQ("PersistentCookieName=CookieValue; SessionCookieName=CookieValue", message.UTF8String);
    cookieStoreFinished = true;
    completionHandler();
}
@end

enum class ShouldEnableProcessPrewarming : bool { No, Yes };
void runWKHTTPCookieStoreWithoutProcessPool(ShouldEnableProcessPrewarming shouldEnableProcessPrewarming)
{
    RetainPtr<NSHTTPCookie> sessionCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"SessionCookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @"127.0.0.1",
    }];
    RetainPtr<NSHTTPCookie> persistentCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"PersistentCookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @"127.0.0.1",
        NSHTTPCookieExpires: [NSDate distantFuture],
    }];
    NSString *alertCookieHTML = @"<script>var cookies = document.cookie.split(';'); for (let i = 0; i < cookies.length; i ++) { cookies[i] = cookies[i].trim(); } cookies.sort(); alert(cookies.join('; '));</script>";

    // NonPersistentDataStore
    RetainPtr<WKWebsiteDataStore> ephemeralStoreWithCookies = [WKWebsiteDataStore nonPersistentDataStore];

    cookieStoreFinished = false;
    [ephemeralStoreWithCookies.get().httpCookieStore setCookie:persistentCookie.get() completionHandler:^{
        WKWebsiteDataStore *ephemeralStoreWithIndependentCookieStorage = [WKWebsiteDataStore nonPersistentDataStore];
        [ephemeralStoreWithIndependentCookieStorage.httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
            ASSERT_EQ(0u, cookies.count);
            cookieStoreFinished = true;
        }];
    }];
    TestWebKitAPI::Util::run(&cookieStoreFinished);

    cookieStoreFinished = false;
    [ephemeralStoreWithCookies.get().httpCookieStore setCookie:sessionCookie.get() completionHandler:^{
        [ephemeralStoreWithCookies.get().httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
            ASSERT_EQ(2u, cookies.count);
            cookieStoreFinished = true;
        }];
    }];
    TestWebKitAPI::Util::run(&cookieStoreFinished);
    cookieStoreFinished = false;

    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().prewarmsProcessesAutomatically = shouldEnableProcessPrewarming == ShouldEnableProcessPrewarming::Yes;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().websiteDataStore = ephemeralStoreWithCookies.get();
    [configuration setProcessPool:processPool.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([[CookieUIDelegate alloc] init]);
    webView.get().UIDelegate = delegate.get();
    [webView loadHTMLString:alertCookieHTML baseURL:[NSURL URLWithString:@"http://127.0.0.1"]];
    TestWebKitAPI::Util::run(&cookieStoreFinished);

    cookieStoreFinished = false;
    [ephemeralStoreWithCookies.get().httpCookieStore deleteCookie:sessionCookie.get() completionHandler:^{
        [ephemeralStoreWithCookies.get().httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
            ASSERT_EQ(1u, cookies.count);
            cookieStoreFinished = true;
        }];
    }];
    TestWebKitAPI::Util::run(&cookieStoreFinished);
    
    // DefaultDataStore
    auto defaultStore = [WKWebsiteDataStore defaultDataStore];
    cookieStoreFinished = false;
    [defaultStore removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:[] {
        cookieStoreFinished = true;
    }];
    TestWebKitAPI::Util::run(&cookieStoreFinished);

    cookieStoreFinished = false;
    [defaultStore.httpCookieStore setCookie:persistentCookie.get() completionHandler:^{
        [defaultStore.httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
            ASSERT_EQ(1u, cookies.count);
            cookieStoreFinished = true;
        }];
    }];
    TestWebKitAPI::Util::run(&cookieStoreFinished);

    cookieStoreFinished = false;
    [defaultStore.httpCookieStore setCookie:sessionCookie.get() completionHandler:^{
        [defaultStore.httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
            ASSERT_EQ(2u, cookies.count);
            cookieStoreFinished = true;
        }];
    }];
    TestWebKitAPI::Util::run(&cookieStoreFinished);

    cookieStoreFinished = false;
    configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().websiteDataStore = defaultStore;
    webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().UIDelegate = delegate.get();
    [webView loadHTMLString:alertCookieHTML baseURL:[NSURL URLWithString:@"http://127.0.0.1"]];
    TestWebKitAPI::Util::run(&cookieStoreFinished);
}

TEST(WKHTTPCookieStore, WithoutProcessPoolWithoutPrewarming)
{
    runWKHTTPCookieStoreWithoutProcessPool(ShouldEnableProcessPrewarming::No);
}

TEST(WKHTTPCookieStore, WithoutProcessPoolWithPrewarming)
{
    runWKHTTPCookieStoreWithoutProcessPool(ShouldEnableProcessPrewarming::Yes);
}

@interface CheckSessionCookieUIDelegate : NSObject <WKUIDelegate>
- (NSString *)alertCookieHTML;
- (NSString *)waitForMessage;
@end

@implementation CheckSessionCookieUIDelegate {
    RetainPtr<NSString> _message;
}

- (void)webView:(WKWebView *)webView runJavaScriptAlertPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(void))completionHandler
{
    _message = message;
    cookieStoreFinished = true;
    completionHandler();
}

- (NSString *)waitForMessage
{
    while (!_message)
        TestWebKitAPI::Util::spinRunLoop();
    return _message.autorelease();
}

- (NSString *)alertCookieHTML
{
    return @"<script>var cookies = document.cookie.split(';'); for (let i = 0; i < cookies.length; i ++) { cookies[i] = cookies[i].trim(); } cookies.sort(); alert(cookies.join('; '));</script>";
}

@end

TEST(WebKit, WKHTTPCookieStoreMultipleViews)
{
    RetainPtr webView1 = adoptNS([TestWKWebView new]);
    [webView1 synchronouslyLoadHTMLString:@"start network process"];

    NSHTTPCookie *sessionCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"SessionCookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @"127.0.0.1",
    }];

    __block bool setCookieDone = false;
    [[webView1 configuration].websiteDataStore.httpCookieStore setCookie:sessionCookie completionHandler:^{
        setCookieDone = true;
    }];
    TestWebKitAPI::Util::run(&setCookieDone);

    RetainPtr delegate = adoptNS([CheckSessionCookieUIDelegate new]);
    [webView1 setUIDelegate:delegate.get()];

    [webView1 loadHTMLString:[delegate alertCookieHTML] baseURL:[NSURL URLWithString:@"http://127.0.0.1"]];
    EXPECT_WK_STREQ([delegate waitForMessage], "SessionCookieName=CookieValue");

    RetainPtr webView2 = adoptNS([TestWKWebView new]);
    [webView2 setUIDelegate:delegate.get()];
    [webView2 loadHTMLString:[delegate alertCookieHTML] baseURL:[NSURL URLWithString:@"http://127.0.0.1"]];
    EXPECT_WK_STREQ([delegate waitForMessage], "SessionCookieName=CookieValue");
}

TEST(WKHTTPCookieStore, WithoutProcessPoolEphemeralSession)
{
    RetainPtr<WKWebsiteDataStore> ephemeralStoreWithCookies = [WKWebsiteDataStore nonPersistentDataStore];
    
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().websiteDataStore = ephemeralStoreWithCookies.get();
    
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([[CheckSessionCookieUIDelegate alloc] init]);
    webView.get().UIDelegate = delegate.get();
    
    RetainPtr<NSHTTPCookie> sessionCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"SessionCookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @"127.0.0.1",
    }];
    
    [ephemeralStoreWithCookies.get().httpCookieStore setCookie:sessionCookie.get() completionHandler:^{
        cookieStoreFinished = true;
    }];
    TestWebKitAPI::Util::run(&cookieStoreFinished);
    cookieStoreFinished = false;
    
    [webView loadHTMLString:[delegate alertCookieHTML] baseURL:[NSURL URLWithString:@"http://127.0.0.1"]];
    EXPECT_WK_STREQ([delegate waitForMessage], "SessionCookieName=CookieValue");
}

static bool areCookiesEqual(NSHTTPCookie *first, NSHTTPCookie *second)
{
    return [first.name isEqual:second.name] && [first.domain isEqual:second.domain] && [first.path isEqual:second.path] && [first.value isEqual:second.value];
}

TEST(WKHTTPCookieStore, WithoutProcessPoolDuplicates)
{
    RetainPtr<WKHTTPCookieStore> httpCookieStore = [WKWebsiteDataStore defaultDataStore].httpCookieStore;
    RetainPtr<NSHTTPCookie> sessionCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"SessionCookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @"127.0.0.1",
    }];

    RetainPtr properties = adoptNS([sessionCookie.get().properties mutableCopy]);
    properties.get()[NSHTTPCookieDomain] = @"localhost";
    RetainPtr<NSHTTPCookie> sessionCookieDifferentDomain = [NSHTTPCookie cookieWithProperties:properties.get()];
    properties.get()[NSHTTPCookieValue] = @"OtherCookieValue";
    RetainPtr<NSHTTPCookie> sessionCookieDifferentValue = [NSHTTPCookie cookieWithProperties:properties.get()];
    cookieStoreFinished = false;

    clearCookies([WKWebsiteDataStore defaultDataStore]);

    [httpCookieStore.get() setCookie:sessionCookie.get() completionHandler:^{
        cookieStoreFinished = true;
    }];
    TestWebKitAPI::Util::run(&cookieStoreFinished);
    cookieStoreFinished = false;

    [httpCookieStore.get() setCookie:sessionCookieDifferentDomain.get() completionHandler:^{
        cookieStoreFinished = true;
    }];
    TestWebKitAPI::Util::run(&cookieStoreFinished);
    cookieStoreFinished = false;

    [httpCookieStore.get() setCookie:sessionCookieDifferentValue.get() completionHandler:^{
        cookieStoreFinished = true;
    }];
    TestWebKitAPI::Util::run(&cookieStoreFinished);
    cookieStoreFinished = false;

    [httpCookieStore.get() getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
        EXPECT_EQ(2u, cookies.count);
        bool sessionCookieExists = false, otherSessionCookieExists = false;
        for (NSHTTPCookie* cookie in cookies) {
            if (areCookiesEqual(cookie, sessionCookie.get()))
                sessionCookieExists = true;
            else if (areCookiesEqual(cookie, sessionCookieDifferentValue.get()))
                otherSessionCookieExists = true;
        }
        EXPECT_TRUE(sessionCookieExists && otherSessionCookieExists);
        cookieStoreFinished = true;
    }];
    TestWebKitAPI::Util::run(&cookieStoreFinished);
}

TEST(WKHTTPCookieStore, CookiesForURL)
{
    WKHTTPCookieStore *cookieStore = [WKWebsiteDataStore defaultDataStore].httpCookieStore;
    NSHTTPCookie *webKitCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"webKitName",
        NSHTTPCookieValue: @"webKitValue",
        NSHTTPCookieDomain: @"webkit.org",
    }];
    NSHTTPCookie *albuquerque = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"appleName",
        NSHTTPCookieValue: @"appleValue",
        NSHTTPCookieDomain: @"apple.org",
    }];

    __block bool done = false;
    RetainPtr webView = adoptNS([TestWKWebView new]);
    [webView synchronouslyLoadHTMLString:@"start network process"];
    [cookieStore setCookie:webKitCookie completionHandler:^{
        [cookieStore setCookie:albuquerque completionHandler:^{
            [cookieStore getCookiesForURL:[NSURL URLWithString:@"https://webkit.org/"] completionHandler:^(NSArray<NSHTTPCookie *> *cookies) {
                EXPECT_EQ(cookies.count, 1ull);
                EXPECT_WK_STREQ(cookies[0].name, "webKitName");
                [cookieStore deleteCookie:webKitCookie completionHandler:^{
                    [cookieStore deleteCookie:albuquerque completionHandler:^{
                        done = true;
                    }];
                }];
            }];
        }];
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(WKHTTPCookieStore, CookieAccessAfterNetworkProcessTermination)
{
    RetainPtr webView = adoptNS([TestWKWebView new]);
    [webView synchronouslyLoadHTMLString:@"start network process" baseURL:[NSURL URLWithString:@"http://example.com/"]];
    kill([WKWebsiteDataStore.defaultDataStore _networkProcessIdentifier], SIGKILL);
    TestWebKitAPI::Util::runFor(Seconds(0.1));
    [webView stringByEvaluatingJavaScript:@"document.cookie = 'key=value'"];
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"document.cookie"], "key=value");
}

// Skip these tests on platforms without rdar://177637761
#if PLATFORM(MAC) && __MAC_OS_X_VERSION_MIN_REQUIRED >= 270000 \
    || ((PLATFORM(MACCATALYST) || PLATFORM(IOS)) && __IPHONE_OS_VERSION_MIN_REQUIRED >= 270000) \
    || (!PLATFORM(MAC) && !PLATFORM(IOS) && !PLATFORM(MACCATALYST))

TEST(WKHTTPCookieStore, WebSocketCookies)
{
    using namespace TestWebKitAPI;
    bool receivedThirdRequest { false };
    uint16_t serverPort { 0 };
    HTTPServer server(TestWebKitAPI::HTTPServer::UseCoroutines::Yes, [&] (Connection connection) -> ConnectionTask { while (true) {
        auto request = co_await connection.awaitableReceiveHTTPRequest();
        auto path = HTTPServer::parsePath(request);
        request.append(0);
        if (path == "/com"_s) {
            co_await connection.awaitableSend(
                "HTTP/1.1 200 OK\r\n"
                "Content-Length: 0\r\n"
                "Set-Cookie: Default=1\r\n"
                "Set-Cookie: SameSite_None=1; SameSite=None\r\n"
                "Set-Cookie: SameSite_None_Secure=1; secure; SameSite=None\r\n"
                "Set-Cookie: SameSite_Lax=1; SameSite=Lax\r\n"
                "Set-Cookie: SameSite_Strict=1; SameSite=Strict\r\n"
                "\r\n"_s);
        } else if (path == "/websocket"_s) {
            EXPECT_TRUE(contains(request.span(), "Host: 127.0.0.1:"_span));
            EXPECT_FALSE(contains(request.span(), "Cookie:"_span));
            receivedThirdRequest = true;
        } else if (path == "/ninja"_s) {
            auto html = [NSString stringWithFormat:@"<script>new WebSocket('ws://127.0.0.1:%d/websocket')</script>", serverPort];
            co_await connection.awaitableSend(HTTPResponse(html).serialize());
        } else
            EXPECT_WK_STREQ(@"SHOULD NOT BE REACH", path);
    } });
    serverPort = server.port();

    RetainPtr webView = adoptNS([WKWebView new]);
    [[[webView configuration] websiteDataStore] _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/com", serverPort]]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://localhost:%d/ninja", serverPort]]]];
    Util::run(&receivedThirdRequest);
}

TEST(WKHTTPCookieStore, WebSocketCookies2)
{
    using namespace TestWebKitAPI;
    bool receivedThirdRequest { false };
    HTTPServer server(TestWebKitAPI::HTTPServer::UseCoroutines::Yes, [&] (Connection connection) -> ConnectionTask { while (true) {
        auto request = co_await connection.awaitableReceiveHTTPRequest();
        auto path = HTTPServer::parsePath(request);
        request.append(0);
        if (path == "http://sitea.example/com"_s) {
            co_await connection.awaitableSend(
                "HTTP/1.1 200 OK\r\n"
                "Content-Length: 0\r\n"
                "Set-Cookie: Default=1\r\n"
                "Set-Cookie: SameSite_None=1; SameSite=None\r\n"
                "Set-Cookie: SameSite_None_Secure=1; secure; SameSite=None\r\n"
                "Set-Cookie: SameSite_Lax=1; SameSite=Lax\r\n"
                "Set-Cookie: SameSite_Strict=1; SameSite=Strict\r\n"
                "\r\n"_s);
        } else if (path == "ws://sitea.example/websocket"_s) {
            EXPECT_TRUE(contains(request.span(), "Host: sitea.example"_span));
            EXPECT_FALSE(contains(request.span(), "Cookie:"_span));
            receivedThirdRequest = true;
        } else if (path == "http://siteb.example/ninja"_s) {
            auto html = @"<script>new WebSocket('ws://siteA.example/websocket')</script>";
            co_await connection.awaitableSend(HTTPResponse(html).serialize());
        } else
            EXPECT_WK_STREQ(@"SHOULD NOT BE REACH", path);
    } });

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:viewConfiguration.get()]);
    [[[webView configuration] websiteDataStore] _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://siteA.example/com"]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://siteB.example/ninja"]]];
    Util::run(&receivedThirdRequest);
}

TEST(WKHTTPCookieStore, WebSocketCookiesFromRedirect)
{
    using namespace TestWebKitAPI;
    bool receivedWebSocket { false };
    uint16_t serverPort { 0 };
    HTTPServer server(TestWebKitAPI::HTTPServer::UseCoroutines::Yes, [&] (Connection connection) -> ConnectionTask { while (true) {
        auto request = co_await connection.awaitableReceiveHTTPRequest();
        auto path = HTTPServer::parsePath(request);
        request.append(0);
        if (path == "/redirect"_s) {
            co_await connection.awaitableSend(
                makeString(
                    "HTTP/1.1 302 Found\r\n"
                    "Location: http://localhost:"_s, serverPort, "/com\r\n"
                    "Content-Length: 0\r\n"
                    "\r\n"_s));
        } else if (path == "/com"_s) {
            co_await connection.awaitableSend(
                makeString(
                    "HTTP/1.1 302 Found\r\n"
                    "Location: http://127.0.0.1:"_s, serverPort, "/destination\r\n"
                    "Set-Cookie: Default=1\r\n"
                    "Set-Cookie: SameSite_None=1; SameSite=None\r\n"
                    "Set-Cookie: SameSite_None_Secure=1; secure; SameSite=None\r\n"
                    "Set-Cookie: SameSite_Lax=1; SameSite=Lax\r\n"
                    "Set-Cookie: SameSite_Strict=1; SameSite=Strict\r\n"
                    "Content-Length: 0\r\n"
                    "\r\n"_s));
        } else if (path == "/destination"_s) {
            EXPECT_TRUE(contains(request.span(), "Host: 127.0.0.1:"_span));
            EXPECT_FALSE(contains(request.span(), "Cookie:"_span));
            co_await connection.awaitableSend(
                "HTTP/1.1 200 OK\r\n"
                "Content-Length: 0\r\n"
                "\r\n"_s);
        } else if (path == "/websocket"_s) {
            EXPECT_TRUE(contains(request.span(), "Host: localhost:"_span));
            EXPECT_FALSE(contains(request.span(), "Cookie:"_span));
            EXPECT_TRUE(contains(request.span(), "Origin: http://127.0.0.1:"_span));
            receivedWebSocket = true;
        } else if (path == "/ninja"_s) {
            auto html = [NSString stringWithFormat:@"<script>new WebSocket('ws://localhost:%d/websocket')</script>", serverPort];
            co_await connection.awaitableSend(HTTPResponse(html).serialize());
        } else
            EXPECT_WK_STREQ(@"SHOULD NOT BE REACH", path);
    } });
    serverPort = server.port();

    RetainPtr webView = adoptNS([WKWebView new]);
    [[[webView configuration] websiteDataStore] _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/redirect", serverPort]]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/ninja", serverPort]]]];
    Util::run(&receivedWebSocket);
}

TEST(WKHTTPCookieStore, WebSocketCookiesThroughRedirect)
{
    using namespace TestWebKitAPI;
    bool receivedWebSocket { false };
    uint16_t serverPort { 0 };
    HTTPServer server(TestWebKitAPI::HTTPServer::UseCoroutines::Yes, [&] (Connection connection) -> ConnectionTask { while (true) {
        auto request = co_await connection.awaitableReceiveHTTPRequest();
        auto path = HTTPServer::parsePath(request);
        request.append(0);
        if (path == "/redirect"_s) {
            co_await connection.awaitableSend(
                makeString(
                    "HTTP/1.1 302 Found\r\n"
                    "Location: http://localhost:"_s, serverPort, "/com\r\n"
                    "Content-Length: 0\r\n"
                    "\r\n"_s));
        } else if (path == "/com"_s) {
            co_await connection.awaitableSend(
                makeString(
                    "HTTP/1.1 302 Found\r\n"
                    "Location: http://127.0.0.1:"_s, serverPort, "/ninja\r\n"
                    "Set-Cookie: Default=1\r\n"
                    "Set-Cookie: SameSite_None=1; SameSite=None\r\n"
                    "Set-Cookie: SameSite_None_Secure=1; secure; SameSite=None\r\n"
                    "Set-Cookie: SameSite_Lax=1; SameSite=Lax\r\n"
                    "Set-Cookie: SameSite_Strict=1; SameSite=Strict\r\n"
                    "Content-Length: 0\r\n"
                    "\r\n"_s));
        } else if (path == "/websocket"_s) {
            EXPECT_TRUE(contains(request.span(), "Host: localhost:"_span));
            EXPECT_FALSE(contains(request.span(), "Cookie:"_span));
            EXPECT_TRUE(contains(request.span(), "Origin: http://127.0.0.1:"_span));
            receivedWebSocket = true;
        } else if (path == "/ninja"_s) {
            EXPECT_TRUE(contains(request.span(), "Host: 127.0.0.1:"_span));
            EXPECT_FALSE(contains(request.span(), "Cookie:"_span));
            auto html = [NSString stringWithFormat:@"<script>new WebSocket('ws://localhost:%d/websocket')</script>", serverPort];
            co_await connection.awaitableSend(HTTPResponse(html).serialize());
        } else
            EXPECT_WK_STREQ(@"SHOULD NOT BE REACH", path);
    } });
    serverPort = server.port();

    RetainPtr webView = adoptNS([WKWebView new]);
    [[[webView configuration] websiteDataStore] _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/redirect", serverPort]]]];
    Util::run(&receivedWebSocket);
}

TEST(WKHTTPCookieStore, WebSocketSetCookiesThroughFirstPartyRedirect)
{
    using namespace TestWebKitAPI;
    bool receivedWebSocket { false };
    uint16_t serverPort { 0 };
    HTTPServer server(TestWebKitAPI::HTTPServer::UseCoroutines::Yes, [&] (Connection connection) -> ConnectionTask { while (true) {
        auto request = co_await connection.awaitableReceiveHTTPRequest();
        auto path = HTTPServer::parsePath(request);
        request.append(0);
        if (path == "/redirect"_s) {
            co_await connection.awaitableSend(
                makeString(
                    "HTTP/1.1 302 Found\r\n"
                    "Location: ws://localhost:"_s, serverPort, "/websocket\r\n"
                    "Set-Cookie: Default=1\r\n"
                    "Set-Cookie: SameSite_None=1; SameSite=None\r\n"
                    "Set-Cookie: SameSite_None_Secure=1; secure; SameSite=None\r\n"
                    "Set-Cookie: SameSite_Lax=1; SameSite=Lax\r\n"
                    "Set-Cookie: SameSite_Strict=1; SameSite=Strict\r\n"
                    "Content-Length: 0\r\n"
                    "\r\n"_s));
        } else if (path == "/websocket"_s) {
            EXPECT_TRUE(contains(request.span(), "Host: localhost:"_span));
            EXPECT_FALSE(contains(request.span(), "Cookie:"_span));
            EXPECT_FALSE(contains(request.span(), "Origin: http://127.0.0.1:"_span));
            receivedWebSocket = true;
        } else if (path == "/ninja"_s) {
            EXPECT_TRUE(contains(request.span(), "Host: 127.0.0.1:"_span));
            EXPECT_FALSE(contains(request.span(), "Cookie:"_span));
            auto html = [NSString stringWithFormat:@"<script>new WebSocket('ws://127.0.0.1:%d/redirect')</script>", serverPort];
            co_await connection.awaitableSend(HTTPResponse(html).serialize());
        } else
            EXPECT_WK_STREQ(@"SHOULD NOT BE REACH", path);
    } });
    serverPort = server.port();

    RetainPtr webView = adoptNS([WKWebView new]);
    [[[webView configuration] websiteDataStore] _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/ninja", serverPort]]]];
    Util::run(&receivedWebSocket);
}

TEST(WKHTTPCookieStore, WebSocketSetCookiesThroughRedirectToThirdParty)
{
    using namespace TestWebKitAPI;
    bool receivedWebSocket { false };
    uint16_t serverPort { 0 };
    HTTPServer server(TestWebKitAPI::HTTPServer::UseCoroutines::Yes, [&] (Connection connection) -> ConnectionTask { while (true) {
        auto request = co_await connection.awaitableReceiveHTTPRequest();
        auto path = HTTPServer::parsePath(request);
        request.append(0);
        if (path == "/redirect"_s) {
            co_await connection.awaitableSend(
                makeString(
                    "HTTP/1.1 302 Found\r\n"
                    "Location: ws://localhost:"_s, serverPort, "/com\r\n"
                    "Content-Length: 0\r\n"
                    "\r\n"_s));
        } else if (path == "/com"_s) {
            co_await connection.awaitableSend(
                makeString(
                    "HTTP/1.1 302 Found\r\n"
                    "Location: ws://127.0.0.1:"_s, serverPort, "/redirect2\r\n"
                    "Set-Cookie: Default=1\r\n"
                    "Set-Cookie: SameSite_None=1; SameSite=None\r\n"
                    "Set-Cookie: SameSite_None_Secure=1; secure; SameSite=None\r\n"
                    "Set-Cookie: SameSite_Lax=1; SameSite=Lax\r\n"
                    "Set-Cookie: SameSite_Strict=1; SameSite=Strict\r\n"
                    "Content-Length: 0\r\n"
                    "\r\n"_s));
        } else if (path == "/redirect2"_s) {
            co_await connection.awaitableSend(
                makeString(
                    "HTTP/1.1 302 Found\r\n"
                    "Location: ws://localhost:"_s, serverPort, "/websocket\r\n"
                    "Content-Length: 0\r\n"
                    "\r\n"_s));
        } else if (path == "/websocket"_s) {
            EXPECT_TRUE(contains(request.span(), "Host: localhost:"_span));
            EXPECT_FALSE(contains(request.span(), "Cookie:"_span));
            receivedWebSocket = true;
        } else if (path == "/ninja"_s) {
            EXPECT_TRUE(contains(request.span(), "Host: 127.0.0.1:"_span));
            EXPECT_FALSE(contains(request.span(), "Cookie:"_span));
            auto html = [NSString stringWithFormat:@"<script>new WebSocket('ws://127.0.0.1:%d/redirect')</script>", serverPort];
            co_await connection.awaitableSend(HTTPResponse(html).serialize());
        } else
            EXPECT_WK_STREQ(@"SHOULD NOT BE REACH", path);
    } });
    serverPort = server.port();

    RetainPtr webView = adoptNS([WKWebView new]);
    [[[webView configuration] websiteDataStore] _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/ninja", serverPort]]]];
    Util::run(&receivedWebSocket);
}

#endif

TEST(WKHTTPCookieStore, CookiesSetBeforeLoad)
{
    TestWebKitAPI::HTTPServer server({
        { "/"_s, { { { "Content-Type"_s, "text/html"_s } }, ""_s } }
    }, TestWebKitAPI::HTTPServer::Protocol::Http);

    RetainPtr<NSHTTPCookie> sessionCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"SessionCookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @"127.0.0.1",
    }];

    RetainPtr<NSHTTPCookie> persistentCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"PersistentCookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @"127.0.0.1",
        NSHTTPCookieExpires: [NSDate distantFuture],
    }];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    configuration.get().websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);

    [configuration.get().websiteDataStore.httpCookieStore setCookie:sessionCookie.get() completionHandler:^{ }];
    [configuration.get().websiteDataStore.httpCookieStore setCookie:persistentCookie.get() completionHandler:^{ }];
    [webView loadRequest:server.request()];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_WK_STREQ(server.lastRequestCookies(), "PersistentCookieName=CookieValue; SessionCookieName=CookieValue");
}

TEST(WKHTTPCookieStore, CookiesSetInAnotherStoreBeforeLoad)
{
    TestWebKitAPI::HTTPServer server({
        { "/"_s, { { { "Content-Type"_s, "text/html"_s } }, ""_s } }
    }, TestWebKitAPI::HTTPServer::Protocol::Http);

    RetainPtr<NSHTTPCookie> sessionCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"SessionCookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @"127.0.0.1",
    }];

    RetainPtr<NSHTTPCookie> persistentCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"PersistentCookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @"127.0.0.1",
        NSHTTPCookieExpires: [NSDate distantFuture],
    }];

    RetainPtr firstDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    RetainPtr secondDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    configuration.get().websiteDataStore = firstDataStore.get();
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);

    [firstDataStore.get().httpCookieStore setCookie:sessionCookie.get() completionHandler:^{ }];
    // Setting cookies in second store should not affect the load with first store.
    [secondDataStore.get().httpCookieStore setCookie:persistentCookie.get() completionHandler:^{ }];
    [webView loadRequest:server.request()];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_WK_STREQ(server.lastRequestCookies(), "SessionCookieName=CookieValue");
}

TEST(WKHTTPCookieStore, SetCookies)
{
    RetainPtr<NSHTTPCookie> sessionCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"SessionCookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @"127.0.0.1",
        NSHTTPCookieSameSitePolicy: @"none",
    }];

    RetainPtr<NSHTTPCookie> persistentCookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"PersistentCookieName",
        NSHTTPCookieValue: @"CookieValue",
        NSHTTPCookieDomain: @"127.0.0.1",
        NSHTTPCookieExpires: [NSDate distantFuture],
    }];

    RetainPtr websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    configuration.get().websiteDataStore = websiteDataStore.get();
    __block bool done = false;
    [websiteDataStore.get().httpCookieStore setCookies:@[sessionCookie.get(), persistentCookie.get()] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    auto sortFunction = ^(NSHTTPCookie *cookie1, NSHTTPCookie *cookie2) {
        return [cookie1.name compare:cookie2.name];
    };
    [websiteDataStore.get().httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
        EXPECT_EQ([cookies count], 2u);
        auto sortedCookies = [cookies sortedArrayUsingComparator:sortFunction];
        EXPECT_WK_STREQ(@"PersistentCookieName", [[sortedCookies objectAtIndex:0] name]);
        EXPECT_WK_STREQ(@"SessionCookieName", [[sortedCookies objectAtIndex:1] name]);
        if ([[sortedCookies objectAtIndex:1] sameSitePolicy])
            EXPECT_WK_STREQ(@"none", [[sortedCookies objectAtIndex:1] sameSitePolicy]);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
}

#if ENABLE(REMOTE_INSPECTOR)

// A driver that reads cookies back after a successful deleteAllCookies must not see any.
TEST(WKHTTPCookieStore, AutomationDeleteAllCookiesWaitsForDeletion)
{
    RetainPtr dataStore = [WKWebsiteDataStore nonPersistentDataStore];

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"DeleteAllCookiesTest"];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:dataStore.get()];
    [configuration setProcessPool:processPool.get()];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadHTMLString:@"start network process" baseURL:[NSURL URLWithString:@"http://example.com/"]];

    // One cookie can be removed too quickly to catch a reply that did not wait.
    constexpr NSUInteger cookieCount = 200;
    RetainPtr cookies = adoptNS([[NSMutableArray alloc] initWithCapacity:cookieCount]);
    for (NSUInteger i = 0; i < cookieCount; ++i) {
        [cookies addObject:[NSHTTPCookie cookieWithProperties:@{
            NSHTTPCookiePath: @"/",
            NSHTTPCookieName: [NSString stringWithFormat:@"cookie%lu", static_cast<unsigned long>(i)],
            NSHTTPCookieValue: @"value",
            NSHTTPCookieDomain: @"example.com",
        }]];
    }

    __block bool done = false;
    [[dataStore httpCookieStore] setCookies:cookies.get() completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [[dataStore httpCookieStore] getAllCookies:^(NSArray<NSHTTPCookie *> *allCookies) {
        EXPECT_EQ([allCookies count], cookieCount);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    RetainPtr handle = [session _registerWebViewForTesting:webView.get()];
    EXPECT_NOT_NULL(handle.get());

    // The store must already be empty by the time the reply arrives.
    __block bool gotReply = false;
    __block NSUInteger cookiesRemainingAtReply = NSNotFound;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        if (![message containsString:@"\"id\":1"])
            return;
        [[dataStore httpCookieStore] getAllCookies:^(NSArray<NSHTTPCookie *> *allCookies) {
            cookiesRemainingAtReply = [allCookies count];
            gotReply = true;
        }];
    }];

    [session _dispatchMessageFromRemoteForTesting:[NSString stringWithFormat:
        @"{\"id\":1,\"method\":\"Automation.deleteAllCookies\",\"params\":{\"browsingContextHandle\":\"%@\"}}", handle.get()]];

    TestWebKitAPI::Util::run(&gotReply);
    EXPECT_EQ(cookiesRemainingAtReply, static_cast<NSUInteger>(0));

    [session _setMessageToFrontendHandlerForTesting:nil];
    [processPool _setAutomationSession:nil];
}

#endif // ENABLE(REMOTE_INSPECTOR)

#if ENABLE(OPT_IN_PARTITIONED_COOKIES)
TEST(WKHTTPCookieStore, PartitionedCookieShouldHavePartitionProperty)
{
    using namespace TestWebKitAPI;

    TestWebKitAPI::HTTPServer server({
        { "/"_s, { { { "Content-Type"_s, "text/html"_s }, { "Set-Cookie"_s, "test=value;Secure;SameSite=None;Partitioned"_s } }, ""_s } }
    }, TestWebKitAPI::HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:viewConfiguration.get()]);
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/"]]];
    [delegate waitForDidFinishNavigation];

    __block bool gotCookieCallback { false };
    [viewConfiguration.get().websiteDataStore.httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
        EXPECT_EQ(cookies.count, 1u);
        EXPECT_WK_STREQ(cookies[0].name, @"test");
        EXPECT_WK_STREQ(cookies[0].value, @"value");
        EXPECT_WK_STREQ(cookies[0].properties[NSHTTPCookieName], @"test");
        EXPECT_WK_STREQ(cookies[0].properties[NSHTTPCookieValue], @"value");
        EXPECT_WK_STREQ(cookies[0].properties[@"StoragePartition"], @"https://example.com");
        gotCookieCallback = true;
    }];
    Util::run(&gotCookieCallback);
}

TEST(WKHTTPCookieStore, DeletePartitionedCookie)
{
    using namespace TestWebKitAPI;

    TestWebKitAPI::HTTPServer server({
        { "/"_s, { { { "Content-Type"_s, "text/html"_s }, { "Set-Cookie"_s, "test=value;Secure;SameSite=None;Partitioned"_s } }, ""_s } }
    }, TestWebKitAPI::HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:viewConfiguration.get()]);
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/"]]];
    [delegate waitForDidFinishNavigation];

    __block bool done { false };
    [viewConfiguration.get().websiteDataStore.httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
        EXPECT_EQ(cookies.count, 1u);
        [viewConfiguration.get().websiteDataStore.httpCookieStore deleteCookie:cookies[0] completionHandler:^{
            [viewConfiguration.get().websiteDataStore.httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
                EXPECT_EQ(cookies.count, 0u);
                done = true;
            }];
        }];
    }];
    Util::run(&done);
}

// An about:blank popup opened by a cross-site iframe is a main frame, but it inherits the iframe's cookie URL and the
// opener's first party, so its document.cookie access is third-party and must not use the WebContent cookie cache.
TEST(WKHTTPCookieStore, PartitionedCookieInAboutBlankPopupFromCrossSiteIframe)
{
    using namespace TestWebKitAPI;

    HTTPServer server({
        { "/"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { { { "Content-Type"_s, "text/html"_s }, { "Set-Cookie"_s, "partitioned=value;Secure;SameSite=None;Partitioned"_s } },
            "<script>"
            "let popup = window.open('about:blank');"
            "alert(popup ? popup.document.cookie : 'no popup');"
            "</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];
    [viewConfiguration preferences].javaScriptCanOpenWindowsAutomatically = YES;

    __block bool webContentProcessTerminated { false };
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        webContentProcessTerminated = true;
    };

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    __block RetainPtr<WKWebView> popupWebView;
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        popupWebView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        [popupWebView setNavigationDelegate:navigationDelegate.get()];
        return popupWebView.get();
    };

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:viewConfiguration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/"]]];
    EXPECT_WK_STREQ(@"partitioned=value", [uiDelegate waitForAlert]);
    EXPECT_NOT_NULL(popupWebView.get());
    EXPECT_FALSE(webContentProcessTerminated);
    EXPECT_WK_STREQ(@"AllExceptPartitioned", [dataStore _thirdPartyCookieBlockingModeForTesting]);
}
#endif // ENABLE(OPT_IN_PARTITIONED_COOKIES)

TEST(WKHTTPCookieStore, SameSiteStrictCookieNotSentOnCrossSiteNavigation)
{
    using namespace TestWebKitAPI;
    bool receivedSameSiteCheck { false };
    bool sameSiteCheckHasCookie { false };
    bool receivedCrossSiteCheck { false };
    bool crossSiteCheckHasCookie { false };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            request.append(0);

            if (path.endsWith("/setcookie"_s)) {
                co_await connection.awaitableSend(
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 4\r\n"
                    "Set-Cookie: id=secret; Path=/; SameSite=Strict\r\n"
                    "\r\n"
                    "Done"_s);
            } else if (path.endsWith("/attacker"_s)) {
                co_await connection.awaitableSend(HTTPResponse("<html><body>attacker page</body></html>"_s).serialize());
            } else if (path.endsWith("/same-site-check"_s)) {
                sameSiteCheckHasCookie = contains(request.span(), "id=secret"_span);
                co_await connection.awaitableSend(HTTPResponse("checked"_s).serialize());
                receivedSameSiteCheck = true;
            } else if (path.endsWith("/cross-site-check"_s)) {
                crossSiteCheckHasCookie = contains(request.span(), "id=secret"_span);
                co_await connection.awaitableSend(HTTPResponse("checked"_s).serialize());
                receivedCrossSiteCheck = true;
            }
        }
    });

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPProxyPort: @(server.port()),
    }];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:dataStore.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://victim.example:%d/setcookie", server.port()]]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://victim.example:%d/same-site-check", server.port()]]]];
    Util::run(&receivedSameSiteCheck);
    EXPECT_TRUE(sameSiteCheckHasCookie);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://attacker.example:%d/attacker", server.port()]]]];
    [webView _test_waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://victim.example:%d/cross-site-check", server.port()]]]];
    Util::run(&receivedCrossSiteCheck);
    EXPECT_FALSE(crossSiteCheckHasCookie);
}
