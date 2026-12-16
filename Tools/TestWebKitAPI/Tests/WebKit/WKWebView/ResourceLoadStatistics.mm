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

#import "Helpers/DeprecatedGlobalValues.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/SiteIsolationUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <WebCore/SQLiteDatabase.h>
#import <WebCore/SQLiteStatement.h>
#import <WebKit/WKFoundation.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKString.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebsiteDataRecordPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/WKWebsiteDataStoreRef.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <wtf/BlockPtr.h>
#import <wtf/HashSet.h>
#import <wtf/MonotonicTime.h>
#import <wtf/RetainPtr.h>
#import <wtf/URL.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/MakeString.h>

static bool resourceLoadStatisticsFinishedNavigation = false;

@interface _WKResourceLoadStatisticsFirstParty : NSObject
@property (nonatomic, readonly) NSString *firstPartyDomain;
@property (nonatomic, readonly) BOOL thirdPartyStorageAccessGranted;
@property (nonatomic, readonly) NSTimeInterval timeLastUpdated;
@end

@interface _WKResourceLoadStatisticsThirdParty : NSObject
@property (nonatomic, readonly) NSString *thirdPartyDomain;
@property (nonatomic, readonly) NSArray<_WKResourceLoadStatisticsFirstParty *> *underFirstParties;
@end

@interface DisableITPDuringNavigationDelegate : NSObject <WKNavigationDelegate>
@end

@implementation DisableITPDuringNavigationDelegate

- (void)webView:(WKWebView *)webView didCommitNavigation:(WKNavigation *)navigation
{
    // Disable ITP so that the WebResourceLoadStatisticsStore gets destroyed before its has a chance to receive the notification from the page.
    [[WKWebsiteDataStore defaultDataStore] _setResourceLoadStatisticsEnabled:NO];
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    resourceLoadStatisticsFinishedNavigation = true;
}

@end

static void ensureITPFileIsCreated()
{
    auto *dataStore = [WKWebsiteDataStore defaultDataStore];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];
    [dataStore _setResourceLoadStatisticsEnabled:NO];
}

// FIXME when rdar://172325390 is resolved
TEST(ResourceLoadStatistics, DISABLED_GrandfatherCallback)
{
    RetainPtr dataStoreConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);
    dataStoreConfiguration.get().pcmMachServiceName = nil;
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);

    NSURL *statisticsDirectoryURL = [NSURL fileURLWithPath:[@"~/Library/WebKit/com.apple.WebKit.TestWebKitAPI/WebsiteData/ResourceLoadStatistics" stringByExpandingTildeInPath] isDirectory:YES];
    NSURL *fileURL = [statisticsDirectoryURL URLByAppendingPathComponent:@"observations.db"];
    [[NSFileManager defaultManager] removeItemAtURL:fileURL error:nil];
    [[NSFileManager defaultManager] removeItemAtURL:statisticsDirectoryURL error:nil];
    EXPECT_FALSE([[NSFileManager defaultManager] fileExistsAtPath:statisticsDirectoryURL.path]);

    static bool grandfatheredFlag;
    static bool doneFlag;

    [dataStore _setResourceLoadStatisticsTestingCallback:^(WKWebsiteDataStore *, NSString *message) {
        ASSERT_TRUE([message isEqualToString:@"Grandfathered"]);
        grandfatheredFlag = true;
    }];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];

    TestWebKitAPI::Util::run(&grandfatheredFlag);

    // Spin the runloop until the resource load statistics file has written to disk.
    // If the test enters a spin loop here, it has failed.
    while (true) {
        if ([[NSFileManager defaultManager] fileExistsAtPath:fileURL.path])
            break;
        TestWebKitAPI::Util::spinRunLoop(1);
    }

    grandfatheredFlag = false;
    doneFlag = false;
    [dataStore removeDataOfTypes:[WKWebsiteDataStore _allWebsiteDataTypesIncludingPrivate]  modifiedSince:[NSDate distantPast] completionHandler:^ {
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
    TestWebKitAPI::Util::spinRunLoop(10);

    // The website data store remove should have completed, but since we removed all of the data types that are monitored by resource load statistics,
    // no grandfathering call should have been made. Note that the database file will not be deleted like in the persistent storage case, only cleared.
    EXPECT_FALSE(grandfatheredFlag);

    doneFlag = false;
    [dataStore removeDataOfTypes:[NSSet setWithObjects:WKWebsiteDataTypeCookies, _WKWebsiteDataTypeResourceLoadStatistics, nil] modifiedSince:[NSDate distantPast] completionHandler:^ {
        doneFlag = true;
    }];

    // Since we did not remove every data type covered by resource load statistics, we do expect that grandfathering took place again.
    // If the test hangs waiting on either of these conditions, it has failed.
    TestWebKitAPI::Util::run(&grandfatheredFlag);
    TestWebKitAPI::Util::run(&doneFlag);
}

TEST(ResourceLoadStatistics, ShouldNotGrandfatherOnStartup)
{
    auto *dataStore = [WKWebsiteDataStore defaultDataStore];

    ensureITPFileIsCreated();

    __block bool callbackFlag = false;

    [dataStore _setResourceLoadStatisticsTestingCallback:^(WKWebsiteDataStore *, NSString *message) {
        ASSERT_TRUE([message isEqualToString:@"PopulatedWithoutGrandfathering"]);
        callbackFlag = true;
    }];

    // We need an active NetworkProcess to perform ResourceLoadStatistics operations.
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];

    TestWebKitAPI::Util::run(&callbackFlag);
}

TEST(ResourceLoadStatistics, ChildProcessesNotLaunched)
{
    // Ensure the shared process pool exists so the data store operations we're about to do work with it.
    WKProcessPool *sharedProcessPool = [WKProcessPool _sharedProcessPool];

    EXPECT_EQ((size_t)0, [sharedProcessPool _pluginProcessCount]);

    auto *dataStore = [WKWebsiteDataStore defaultDataStore];

    NSURL *statisticsDirectoryURL = [NSURL fileURLWithPath:[@"~/Library/WebKit/com.apple.WebKit.TestWebKitAPI/WebsiteData/ResourceLoadStatistics" stringByExpandingTildeInPath] isDirectory:YES];
    NSURL *targetURL = [statisticsDirectoryURL URLByAppendingPathComponent:@"observations.db"];

    ensureITPFileIsCreated();

    __block bool callbackFlag = false;

    [dataStore _setResourceLoadStatisticsTestingCallback:^(WKWebsiteDataStore *, NSString *message) {
        // Only if the database store is default-enabled do we need to check that this first message is correct.
        EXPECT_TRUE([message isEqualToString:@"PopulatedWithoutGrandfathering"]);
        callbackFlag = true;
    }];

    // We need an active NetworkProcess to perform ResourceLoadStatistics operations.
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];

    TestWebKitAPI::Util::run(&callbackFlag);

    EXPECT_TRUE([[NSFileManager defaultManager] fileExistsAtPath:targetURL.path]);

    webView.clear();

    EXPECT_EQ((size_t)0, [sharedProcessPool _pluginProcessCount]);
}

TEST(ResourceLoadStatistics, IPCAfterStoreDestruction)
{
    [[WKWebsiteDataStore defaultDataStore] _setResourceLoadStatisticsEnabled:YES];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);

    // Test page requires window.internals.
#if WK_HAVE_C_SPI
    WKRetainPtr<WKContextRef> context = adoptWK(TestWebKitAPI::Util::createContextForInjectedBundleTest("InternalsInjectedBundleTest"));
    configuration.get().processPool = (WKProcessPool *)context.get();
#endif

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr navigationDelegate = adoptNS([[DisableITPDuringNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"notify-resourceLoadObserver" withExtension:@"html"]]];

    TestWebKitAPI::Util::run(&resourceLoadStatisticsFinishedNavigation);
}

static void cleanupITPDatabase(WKWebsiteDataStore *dataStore)
{
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    // Make sure 'evil.com' is not in our data set.
    static bool doneFlag;
    static bool dataSyncCompleted;
    [dataStore _setResourceLoadStatisticsTestingCallback:^(WKWebsiteDataStore *, NSString *message) {
        if (![message isEqualToString:@"Storage Synced"])
            return;

        dataSyncCompleted = true;
    }];
    [dataStore _clearPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(void) {
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Trigger ITP to process its data to force a sync to persistent storage.
    [dataStore _processStatisticsAndDataRecords: ^(void) {
        doneFlag = true;
    }];
    
    TestWebKitAPI::Util::run(&doneFlag);
    TestWebKitAPI::Util::run(&dataSyncCompleted);
    
    TestWebKitAPI::Util::spinRunLoop(1);

    [dataStore _setResourceLoadStatisticsEnabled:NO];
}

TEST(ResourceLoadStatistics, EnableDisableITP)
{
    // Ensure the shared process pool exists so the data store operations we're about to do work with it.
    auto *sharedProcessPool = [WKProcessPool _sharedProcessPool];
    auto *dataStore = [WKWebsiteDataStore defaultDataStore];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setProcessPool: sharedProcessPool];
    configuration.get().websiteDataStore = dataStore;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    
    [webView loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    cleanupITPDatabase(dataStore);

    // ITP should be off, no URLs are prevalent.
    static bool doneFlag;
    [dataStore _getIsPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(BOOL prevalent) {
        EXPECT_FALSE(prevalent);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Turn it on
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    [webView loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];
    
    // ITP should be on, but nothing was registered as prevalent yet.
    doneFlag = false;
    [dataStore _getIsPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(BOOL prevalent) {
        EXPECT_FALSE(prevalent);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Teach ITP about a bad origin:
    doneFlag = false;
    [dataStore _setPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(void) {
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    [webView loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    // ITP should be on, and know about 'evil.com'
    doneFlag = false;
    [dataStore _getIsPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(BOOL prevalent) {
        EXPECT_TRUE(prevalent);
        doneFlag = true;
    }];
    
    TestWebKitAPI::Util::run(&doneFlag);

    // Turn it off
    [dataStore _setResourceLoadStatisticsEnabled:NO];

    [webView loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    // ITP should be off, no URLs are prevalent.
    doneFlag = false;
    [dataStore _getIsPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(BOOL prevalent) {
        EXPECT_FALSE(prevalent);
        doneFlag = true;
    }];
    
    TestWebKitAPI::Util::run(&doneFlag);
}

TEST(ResourceLoadStatistics, NetworkProcessRestart)
{
    // Ensure the shared process pool exists so the data store operations we're about to do work with it.
    auto *sharedProcessPool = [WKProcessPool _sharedProcessPool];
    auto *dataStore = [WKWebsiteDataStore defaultDataStore];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setProcessPool: sharedProcessPool];
    configuration.get().websiteDataStore = dataStore;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    cleanupITPDatabase(dataStore);

    // Turn it on
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    [webView loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    // ITP should be on, but nothing was registered as prevalent yet.
    static bool doneFlag;
    [dataStore _getIsPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(BOOL prevalent) {
        EXPECT_FALSE(prevalent);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Teach ITP about a bad origin:
    doneFlag = false;
    [dataStore _setPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(void) {
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    [webView loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    // ITP should be on, and know about 'evil.com'
    doneFlag = false;
    [dataStore _getIsPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(BOOL prevalent) {
        EXPECT_TRUE(prevalent);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    static bool dataSyncCompleted;
    [dataStore _setResourceLoadStatisticsTestingCallback:^(WKWebsiteDataStore *, NSString *message) {
        if (![message isEqualToString:@"Storage Synced"])
            return;
        dataSyncCompleted = true;
    }];

    // Tell ITP to process data so it will sync the new 'bad guy' to persistent storage:
    [dataStore _processStatisticsAndDataRecords: ^(void) {
        doneFlag = true;
     }];

    TestWebKitAPI::Util::run(&doneFlag);
    TestWebKitAPI::Util::run(&dataSyncCompleted);

    TestWebKitAPI::Util::spinRunLoop(1);

    [configuration.get().websiteDataStore _terminateNetworkProcess];

    RetainPtr webView2 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView2 loadHTMLString:@"WebKit Test 2" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView2 _test_waitForDidFinishNavigation];

    // ITP should be on, and know about 'evil.com'
    doneFlag = false;
    [dataStore _getIsPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(BOOL prevalent) {
        EXPECT_TRUE(prevalent);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Turn it off
    [dataStore _setResourceLoadStatisticsEnabled:NO];

    [webView loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    // ITP should be off, no URLs are prevalent.
    doneFlag = false;
    [dataStore _getIsPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(BOOL prevalent) {
        EXPECT_FALSE(prevalent);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    TestWebKitAPI::Util::spinRunLoop(1);

    [configuration.get().websiteDataStore _terminateNetworkProcess];

    RetainPtr webView3 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView3 loadHTMLString:@"WebKit Test 3" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView3 _test_waitForDidFinishNavigation];

    TestWebKitAPI::Util::run(&doneFlag);

    // ITP should still be off, and should not know about 'evil.com'
    doneFlag = false;
    [dataStore _getIsPrevalentDomain:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(BOOL prevalent) {
        EXPECT_FALSE(prevalent);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
}

@interface DataTaskIdentifierCollisionDelegate : NSObject <WKNavigationDelegate, WKUIDelegate>
- (Vector<String>)waitForMessages:(size_t)count;
@end

@implementation DataTaskIdentifierCollisionDelegate {
    Vector<String> _messages;
}

- (void)webView:(WKWebView *)webView runJavaScriptAlertPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(void))completionHandler
{
    _messages.append(message);
    completionHandler();
}

- (Vector<String>)waitForMessages:(size_t)messageCount
{
    while (_messages.size() < messageCount)
        TestWebKitAPI::Util::spinRunLoop();
    return std::exchange(_messages, { });
}

- (void)webView:(WKWebView *)webView didReceiveAuthenticationChallenge:(NSURLAuthenticationChallenge *)challenge completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition disposition, NSURLCredential * credential))completionHandler
{
    completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
}

@end

void waitUntilTwoServersConnected(const unsigned& serversConnected, CompletionHandler<void()>&& completionHandler)
{
    if (serversConnected >= 2) {
        completionHandler();
        return;
    }
    dispatch_async(mainDispatchQueueSingleton(), makeBlockPtr([&serversConnected, completionHandler = WTF::move(completionHandler)] () mutable {
        waitUntilTwoServersConnected(serversConnected, WTF::move(completionHandler));
    }).get());
}

TEST(ResourceLoadStatistics, DataTaskIdentifierCollision)
{
    using namespace TestWebKitAPI;

    unsigned serversConnected { 0 };
    constexpr auto header = "HTTP/1.1 200 OK\r\nContent-Length: 27\r\n\r\n"_s;

    HTTPServer httpsServer([&] (const Connection& connection) {
        serversConnected++;
        waitUntilTwoServersConnected(serversConnected, [=] {
            connection.receiveHTTPRequest([=](Vector<char>&&) {
                connection.send(makeString(header, "<script>alert('1')</script>"_s));
            });
        });
    }, HTTPServer::Protocol::HttpsProxy);

    HTTPServer httpServer([&] (const Connection& connection) {
        serversConnected++;
        waitUntilTwoServersConnected(serversConnected, [=] {
            connection.receiveHTTPRequest([=](Vector<char>&&) {
                connection.send(makeString(header, "<script>alert('2')</script>"_s));
            });
        });
    });

    RetainPtr storeConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);
    storeConfiguration.get().httpsProxy = [NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", httpsServer.port()]];
    storeConfiguration.get().allowsServerPreconnect = NO;
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];

    RetainPtr webView1 = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100) configuration:viewConfiguration.get() addToWindow:NO]);
    [webView1 synchronouslyLoadHTMLString:@"start network process and initialize data store"];
    RetainPtr delegate = adoptNS([DataTaskIdentifierCollisionDelegate new]);
    RetainPtr webView2 = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100) configuration:viewConfiguration.get() addToWindow:NO]);
    [webView1 setUIDelegate:delegate.get()];
    [webView1 setNavigationDelegate:delegate.get()];
    [webView2 setUIDelegate:delegate.get()];
    [webView2 setNavigationDelegate:delegate.get()];
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    [dataStore _setResourceLoadStatisticsDebugMode:YES];

    __block bool isolatedSessionDomain = false;
    __block NSURL *prevalentExample = [NSURL URLWithString:@"https://prevalent-example.com/"];
    [dataStore _logUserInteraction:prevalentExample completionHandler:^{
        [dataStore _setPrevalentDomain:prevalentExample completionHandler: ^(void) {
            [dataStore _scheduleCookieBlockingUpdate:^{
                isolatedSessionDomain = true;
            }];
        }];
    }];
    TestWebKitAPI::Util::run(&isolatedSessionDomain);

    [webView1 loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/", httpServer.port()]]]];
    [webView2 loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://prevalent-example.com/"]]];

    auto messages = [delegate waitForMessages:2];
    auto contains = [] (const Vector<String>& array, ASCIILiteral expected) {
        for (auto& s : array) {
            if (s == expected)
                return true;
        }
        return false;
    };
    EXPECT_TRUE(contains(messages, "1"_s));
    EXPECT_TRUE(contains(messages, "2"_s));
}

TEST(ResourceLoadStatistics, NoMessagesWhenNotTesting)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]).get()]);
    [configuration setWebsiteDataStore:dataStore.get()];
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
    [webView synchronouslyLoadTestPageNamed:@"simple"];
    EXPECT_FALSE([WKWebsiteDataStore _defaultDataStoreExists]);
}

TEST(ResourceLoadStatistics, FlushObserverWhenWebPageIsClosedByJavaScript)
{
    auto *sharedProcessPool = [WKProcessPool _sharedProcessPool];
    auto *dataStore = [WKWebsiteDataStore defaultDataStore];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setProcessPool: sharedProcessPool];
    configuration.get().websiteDataStore = dataStore;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    [dataStore _setResourceLoadStatisticsEnabled:YES];

    static bool doneFlag = false;
    [dataStore _clearResourceLoadStatistics:^(void) {
        doneFlag = true;
    }];

    static bool statisticsUpdated = false;
    [dataStore _setResourceLoadStatisticsTestingCallback:^(WKWebsiteDataStore *, NSString *message) {
        if (![message isEqualToString:@"Statistics Updated"])
            return;
        statisticsUpdated = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Seed test data in the web process' observer.
    doneFlag = false;
    [sharedProcessPool _seedResourceLoadStatisticsForTestingWithFirstParty:[NSURL URLWithString:@"http://webkit.org"] thirdParty:[NSURL URLWithString:@"http://evil.com"] shouldScheduleNotification:NO completionHandler: ^() {
        doneFlag = true;
    }];
    
    TestWebKitAPI::Util::run(&doneFlag);

    // Check that the third-party is not yet registered.
    doneFlag = false;
    [dataStore _isRegisteredAsSubresourceUnderFirstParty:[NSURL URLWithString:@"http://webkit.org"] thirdParty:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(BOOL isRegistered) {
        EXPECT_FALSE(isRegistered);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    statisticsUpdated = false;
    [webView loadHTMLString:@"<body><script>close();</script></body>" baseURL:[NSURL URLWithString:@"http://webkit.org"]];

    // Wait for the statistics to be updated in the network process.
    TestWebKitAPI::Util::run(&statisticsUpdated);

    // Check that the third-party is now registered.
    doneFlag = false;
    [dataStore _isRegisteredAsSubresourceUnderFirstParty:[NSURL URLWithString:@"http://webkit.org"] thirdParty:[NSURL URLWithString:@"http://evil.com"] completionHandler: ^(BOOL isRegistered) {
        EXPECT_TRUE(isRegistered);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
}

TEST(ResourceLoadStatistics, GetResourceLoadStatisticsDataSummary)
{
    auto *sharedProcessPool = [WKProcessPool _sharedProcessPool];
    auto *dataStore = [WKWebsiteDataStore defaultDataStore];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setProcessPool: sharedProcessPool];
    configuration.get().websiteDataStore = dataStore;

    RetainPtr webView1 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr webView2 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr webView3 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView1 loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView1 _test_waitForDidFinishNavigation];
    [webView2 loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit2.org"]];
    [webView2 _test_waitForDidFinishNavigation];
    [webView3 loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit3.org"]];
    [webView3 _test_waitForDidFinishNavigation];

    [dataStore _setResourceLoadStatisticsEnabled:YES];

    __block bool doneFlag = false;
    [dataStore _setThirdPartyCookieBlockingMode:true onlyOnSitesWithoutUserInteraction:false completionHandler: ^(void) {
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    doneFlag = false;
    [dataStore _clearResourceLoadStatistics:^(void) {
        doneFlag = true;
    }];

    static bool statisticsUpdated = false;
    [dataStore _setResourceLoadStatisticsTestingCallback:^(WKWebsiteDataStore *, NSString *message) {
        if (![message isEqualToString:@"Statistics Updated"])
            return;
        statisticsUpdated = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Set two third parties to be prevalent, leave evil1.com as non-prevalent to ensure
    // this call returns all third parties.
    doneFlag = false;
    [dataStore _setPrevalentDomain:[NSURL URLWithString:@"http://evil2.com"] completionHandler: ^(void) {
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    doneFlag = false;
    [dataStore _setPrevalentDomain:[NSURL URLWithString:@"http://evil3.com"] completionHandler: ^(void) {
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Capture time for comparison later.
    NSTimeInterval beforeUpdatingTime = [[NSDate date] timeIntervalSince1970];

    // Seed test data in the web process' observer.

    // evil1
    doneFlag = false;
    [sharedProcessPool _seedResourceLoadStatisticsForTestingWithFirstParty:[NSURL URLWithString:@"http://webkit.org"] thirdParty:[NSURL URLWithString:@"http://evil1.com"] shouldScheduleNotification:NO completionHandler: ^() {
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);

    doneFlag = false;
    [sharedProcessPool _seedResourceLoadStatisticsForTestingWithFirstParty:[NSURL URLWithString:@"http://webkit2.org"] thirdParty:[NSURL URLWithString:@"http://evil1.com"] shouldScheduleNotification:NO completionHandler: ^() {
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);

    // evil2
    doneFlag = false;
    [sharedProcessPool _seedResourceLoadStatisticsForTestingWithFirstParty:[NSURL URLWithString:@"http://webkit.org"] thirdParty:[NSURL URLWithString:@"http://evil2.com"] shouldScheduleNotification:NO completionHandler: ^() {
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);

    // evil3
    doneFlag = false;
    [sharedProcessPool _seedResourceLoadStatisticsForTestingWithFirstParty:[NSURL URLWithString:@"http://webkit.org"] thirdParty:[NSURL URLWithString:@"http://evil3.com"] shouldScheduleNotification:NO completionHandler: ^() {
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);
    doneFlag = false;
    [sharedProcessPool _seedResourceLoadStatisticsForTestingWithFirstParty:[NSURL URLWithString:@"http://webkit2.org"] thirdParty:[NSURL URLWithString:@"http://evil3.com"] shouldScheduleNotification:NO completionHandler: ^() {
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);
    doneFlag = false;
    [sharedProcessPool _seedResourceLoadStatisticsForTestingWithFirstParty:[NSURL URLWithString:@"http://webkit3.org"] thirdParty:[NSURL URLWithString:@"http://evil3.com"] shouldScheduleNotification:NO completionHandler: ^() {
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);

    statisticsUpdated = false;
    [webView1 loadHTMLString:@"<body><script>close();</script></body>" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView2 loadHTMLString:@"<body><script>close();</script></body>" baseURL:[NSURL URLWithString:@"http://webkit2.org"]];
    [webView3 loadHTMLString:@"<body><script>close();</script></body>" baseURL:[NSURL URLWithString:@"http://webkit3.org"]];

    // Wait for the statistics to be updated in the network process.
    TestWebKitAPI::Util::run(&statisticsUpdated);

    // Check that the third-party evil1 is now registered as subresource.
    doneFlag = false;
    [dataStore _isRegisteredAsSubresourceUnderFirstParty:[NSURL URLWithString:@"http://webkit.org"] thirdParty:[NSURL URLWithString:@"http://evil1.com"] completionHandler: ^(BOOL isRegistered) {
        EXPECT_TRUE(isRegistered);
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);
    doneFlag = false;
    [dataStore _isRegisteredAsSubresourceUnderFirstParty:[NSURL URLWithString:@"http://webkit2.org"] thirdParty:[NSURL URLWithString:@"http://evil1.com"] completionHandler: ^(BOOL isRegistered) {
        EXPECT_TRUE(isRegistered);
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);

    // Check that the third-party evil2 is now registered as subresource.
    doneFlag = false;
    [dataStore _isRegisteredAsSubresourceUnderFirstParty:[NSURL URLWithString:@"http://webkit.org"] thirdParty:[NSURL URLWithString:@"http://evil2.com"] completionHandler: ^(BOOL isRegistered) {
        EXPECT_TRUE(isRegistered);
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);

    // Check that the third-party evil3 is now registered as subresource.
    doneFlag = false;
    [dataStore _isRegisteredAsSubresourceUnderFirstParty:[NSURL URLWithString:@"http://webkit.org"] thirdParty:[NSURL URLWithString:@"http://evil3.com"] completionHandler: ^(BOOL isRegistered) {
        EXPECT_TRUE(isRegistered);
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);
    doneFlag = false;
    [dataStore _isRegisteredAsSubresourceUnderFirstParty:[NSURL URLWithString:@"http://webkit2.org"] thirdParty:[NSURL URLWithString:@"http://evil3.com"] completionHandler: ^(BOOL isRegistered) {
        EXPECT_TRUE(isRegistered);
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);
    doneFlag = false;
    [dataStore _isRegisteredAsSubresourceUnderFirstParty:[NSURL URLWithString:@"http://webkit3.org"] thirdParty:[NSURL URLWithString:@"http://evil3.com"] completionHandler: ^(BOOL isRegistered) {
        EXPECT_TRUE(isRegistered);
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);

    // Collect the ITP data summary which should include all third parties in the
    // order: [evil3.com, evil1.com, evil2.com] sorted by number of first parties
    // it appears under or redirects to.
    doneFlag = false;
    [dataStore _getResourceLoadStatisticsDataSummary:^void(NSArray<_WKResourceLoadStatisticsThirdParty *> *thirdPartyData)
    {
        EXPECT_EQ(static_cast<int>([thirdPartyData count]), 3);
        NSEnumerator *thirdPartyDomains = [thirdPartyData objectEnumerator];

        // evil3
        _WKResourceLoadStatisticsThirdParty *evil3ThirdParty = [thirdPartyDomains nextObject];
        EXPECT_WK_STREQ(evil3ThirdParty.thirdPartyDomain, @"evil3.com");

        NSEnumerator *evil3Enumerator = [evil3ThirdParty.underFirstParties objectEnumerator];
        _WKResourceLoadStatisticsFirstParty *evil3FirstParty1 = [evil3Enumerator nextObject];
        _WKResourceLoadStatisticsFirstParty *evil3FirstParty2 = [evil3Enumerator nextObject];
        _WKResourceLoadStatisticsFirstParty *evil3FirstParty3 = [evil3Enumerator nextObject];

        EXPECT_WK_STREQ(evil3FirstParty1.firstPartyDomain, @"webkit2.org");
        EXPECT_WK_STREQ(evil3FirstParty2.firstPartyDomain, @"webkit.org");
        EXPECT_WK_STREQ(evil3FirstParty3.firstPartyDomain, @"webkit3.org");

        EXPECT_FALSE(evil3FirstParty1.thirdPartyStorageAccessGranted);
        EXPECT_FALSE(evil3FirstParty2.thirdPartyStorageAccessGranted);
        EXPECT_FALSE(evil3FirstParty3.thirdPartyStorageAccessGranted);

        NSTimeInterval rightNow = [[NSDate date] timeIntervalSince1970];

        // Check timestamp for evil3 is reported as being within the correct range.
        NSTimeInterval evil1TimeLastUpdated = evil3FirstParty1.timeLastUpdated;
        NSTimeInterval evil2TimeLastUpdated = evil3FirstParty2.timeLastUpdated;
        NSTimeInterval evil3TimeLastUpdated = evil3FirstParty3.timeLastUpdated;

        EXPECT_TRUE(beforeUpdatingTime < evil1TimeLastUpdated);
        EXPECT_TRUE(beforeUpdatingTime < evil2TimeLastUpdated);
        EXPECT_TRUE(beforeUpdatingTime < evil3TimeLastUpdated);

        NSTimeInterval evil1HourDifference = (rightNow - evil1TimeLastUpdated) / 3600;
        NSTimeInterval evil2HourDifference = (rightNow - evil2TimeLastUpdated) / 3600;
        NSTimeInterval evil3HourDifference = (rightNow - evil3TimeLastUpdated) / 3600;

        EXPECT_TRUE(evil1HourDifference < 24*3600);
        EXPECT_TRUE(evil2HourDifference < 24*3600);
        EXPECT_TRUE(evil3HourDifference < 24*3600);

        // evil1
        _WKResourceLoadStatisticsThirdParty *evil1ThirdParty = [thirdPartyDomains nextObject];
        EXPECT_WK_STREQ(evil1ThirdParty.thirdPartyDomain, @"evil1.com");

        NSEnumerator *evil1Enumerator = [evil1ThirdParty.underFirstParties objectEnumerator];
        _WKResourceLoadStatisticsFirstParty *evil1FirstParty1= [evil1Enumerator nextObject];
        _WKResourceLoadStatisticsFirstParty *evil1FirstParty2 = [evil1Enumerator nextObject];

        EXPECT_WK_STREQ(evil1FirstParty1.firstPartyDomain, @"webkit2.org");
        EXPECT_WK_STREQ(evil1FirstParty2.firstPartyDomain, @"webkit.org");

        EXPECT_FALSE(evil1FirstParty1.thirdPartyStorageAccessGranted);
        EXPECT_FALSE(evil1FirstParty2.thirdPartyStorageAccessGranted);

        // Check timestamp for evil1 is reported as being within the correct range.
        evil1TimeLastUpdated = evil1FirstParty1.timeLastUpdated;
        evil2TimeLastUpdated = evil1FirstParty2.timeLastUpdated;

        EXPECT_TRUE(beforeUpdatingTime < evil1TimeLastUpdated);
        EXPECT_TRUE(beforeUpdatingTime < evil2TimeLastUpdated);

        evil1HourDifference = (rightNow - evil1TimeLastUpdated) / 3600;
        evil2HourDifference = (rightNow - evil2TimeLastUpdated) / 3600;

        EXPECT_TRUE(evil1HourDifference < 24*3600);
        EXPECT_TRUE(evil2HourDifference < 24*3600);

        // evil2
        _WKResourceLoadStatisticsThirdParty *evil2ThirdParty = [thirdPartyDomains nextObject];
        EXPECT_WK_STREQ(evil2ThirdParty.thirdPartyDomain, @"evil2.com");

        NSEnumerator *evil2Enumerator = [evil2ThirdParty.underFirstParties objectEnumerator];
        _WKResourceLoadStatisticsFirstParty *evil2FirstParty1 = [evil2Enumerator nextObject];

        EXPECT_WK_STREQ(evil2FirstParty1.firstPartyDomain, @"webkit.org");
        EXPECT_FALSE(evil2FirstParty1.thirdPartyStorageAccessGranted);

        // Check timestamp for evil2 is reported as being within the correct range.
        evil1TimeLastUpdated = evil1FirstParty1.timeLastUpdated;

        EXPECT_TRUE(beforeUpdatingTime < evil1TimeLastUpdated);

        evil1HourDifference = (rightNow - evil1TimeLastUpdated) / 3600;

        EXPECT_TRUE(evil1HourDifference < 24*3600);

        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
}

TEST(ResourceLoadStatistics, MigrateDataFromIncorrectCreateTableSchema)
{
    auto *sharedProcessPool = [WKProcessPool _sharedProcessPool];

    auto defaultFileManager = [NSFileManager defaultManager];
    NSURL *itpRootURL = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"MigrateDataFromIncorrectCreateTableSchemaTest"] isDirectory:YES];
    NSURL *fileURL = [itpRootURL URLByAppendingPathComponent:@"observations.db"];
    [defaultFileManager removeItemAtPath:itpRootURL.path error:nil];
    EXPECT_FALSE([defaultFileManager fileExistsAtPath:itpRootURL.path]);

    // Load an incorrect database schema with pre-seeded ITP data.
    // This data should be migrated into the new database.
    [defaultFileManager createDirectoryAtURL:itpRootURL withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *newFileURL = [NSBundle.test_resourcesBundle URLForResource:@"incorrectCreateTableSchema" withExtension:@"db"];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:newFileURL.path]);
    [defaultFileManager copyItemAtPath:newFileURL.path toPath:fileURL.path error:nil];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:fileURL.path]);

    RetainPtr dataStoreConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);
    dataStoreConfiguration.get()._resourceLoadStatisticsDirectory = itpRootURL;
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setProcessPool: sharedProcessPool];
    configuration.get().websiteDataStore = dataStore.get();

    // We need an active NetworkProcess to perform ResourceLoadStatistics operations.
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    [webView loadHTMLString:@"" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    __block bool doneFlag = false;
    [dataStore _setThirdPartyCookieBlockingMode:YES onlyOnSitesWithoutUserInteraction:NO completionHandler:^{
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);

    // Check that the pre-seeded data is in the new database after migrating.
    doneFlag = false;
    [dataStore _isRegisteredAsSubresourceUnderFirstParty:[NSURL URLWithString:@"http://apple.com"] thirdParty:[NSURL URLWithString:@"http://webkit.org"] completionHandler: ^(BOOL isRegistered) {
        EXPECT_TRUE(isRegistered);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
    
    // To make sure creation of unique indices is maintained, try to insert the same data
    // again and make sure the timestamp is replaced, and there is only one entry.
    static bool statisticsUpdated = false;
    [dataStore _setResourceLoadStatisticsTestingCallback:^(WKWebsiteDataStore *, NSString *message) {
        if (![message isEqualToString:@"Statistics Updated"])
            return;
        statisticsUpdated = true;
    }];
    
    doneFlag = false;
    [sharedProcessPool _seedResourceLoadStatisticsForTestingWithFirstParty:[NSURL URLWithString:@"http://apple.com"] thirdParty:[NSURL URLWithString:@"http://webkit.org"] shouldScheduleNotification:NO completionHandler: ^() {
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
    
    statisticsUpdated = false;
    [webView loadHTMLString:@"<body><script>close();</script></body>" baseURL:[NSURL URLWithString:@"http://webkit.org"]];

    // Wait for the statistics to be updated in the network process.
    TestWebKitAPI::Util::run(&statisticsUpdated);

    doneFlag = false;
    [dataStore _getResourceLoadStatisticsDataSummary:^void(NSArray<_WKResourceLoadStatisticsThirdParty *> *thirdPartyData)
    {
        EXPECT_EQ(static_cast<int>([thirdPartyData count]), 1);
        NSEnumerator *thirdPartyDomains = [thirdPartyData objectEnumerator];

        _WKResourceLoadStatisticsThirdParty *thirdParty = [thirdPartyDomains nextObject];
        EXPECT_WK_STREQ(thirdParty.thirdPartyDomain, @"webkit.org");

        NSEnumerator *enumerator = [thirdParty.underFirstParties objectEnumerator];
        _WKResourceLoadStatisticsFirstParty *firstParty = [enumerator nextObject];

        EXPECT_WK_STREQ(firstParty.firstPartyDomain, @"apple.com");

        // Check timestamp for first party was updated.
        NSTimeInterval firstPartyLastUpdated = firstParty.timeLastUpdated;
        EXPECT_GT(firstPartyLastUpdated, 0);

        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
}

// FIXME when rdar://136535465 is resolved
TEST(ResourceLoadStatistics, DISABLED_MigrateDataFromMissingTopFrameUniqueRedirectSameSiteStrictTableSchema)
{
    auto *sharedProcessPool = [WKProcessPool _sharedProcessPool];

    auto defaultFileManager = [NSFileManager defaultManager];
    auto *dataStore = [WKWebsiteDataStore defaultDataStore];
    NSURL *itpRootURL = [[dataStore _configuration] _resourceLoadStatisticsDirectory];
    NSURL *fileURL = [itpRootURL URLByAppendingPathComponent:@"observations.db"];
    [defaultFileManager removeItemAtPath:itpRootURL.path error:nil];
    EXPECT_FALSE([defaultFileManager fileExistsAtPath:itpRootURL.path]);

    // Load an incorrect database schema with pre-seeded ITP data.
    [defaultFileManager createDirectoryAtURL:itpRootURL withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *newFileURL = [NSBundle.test_resourcesBundle URLForResource:@"missingTopFrameUniqueRedirectSameSiteStrictTableSchema" withExtension:@"db"];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:newFileURL.path]);
    [defaultFileManager copyItemAtPath:newFileURL.path toPath:fileURL.path error:nil];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:fileURL.path]);

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setProcessPool: sharedProcessPool];
    configuration.get().websiteDataStore = dataStore;

    // We need an active NetworkProcess to perform ResourceLoadStatistics operations.
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];

    __block bool doneFlag = false;
    // Since the database should not be deleted, the pre-seeded data should
    // still be there after initializing ITP.
    [dataStore _isRegisteredAsSubresourceUnderFirstParty:[NSURL URLWithString:@"http://apple.com"] thirdParty:[NSURL URLWithString:@"http://webkit.org"] completionHandler: ^(BOOL isRegistered) {
        EXPECT_TRUE(isRegistered);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
    
    // Check to make sure all tables are accounted for.
    doneFlag = false;
    [dataStore _statisticsDatabaseHasAllTables:^(BOOL hasAllTables) {
        EXPECT_TRUE(hasAllTables);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
}

TEST(ResourceLoadStatistics, CanAccessDataSummaryWithNoProcessPool)
{
    NSURL *itpRootURL = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"CanAccessDataSummaryWithNoProcessPoolTest"] isDirectory:YES];
    auto defaultFileManager = [NSFileManager defaultManager];
    NSURL *fileURL = [itpRootURL URLByAppendingPathComponent:@"observations.db"];
    [defaultFileManager removeItemAtPath:itpRootURL.path error:nil];
    EXPECT_FALSE([defaultFileManager fileExistsAtPath:itpRootURL.path]);

    // Load a a pre-seeded ITP database.
    [defaultFileManager createDirectoryAtURL:itpRootURL withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *newFileURL = [NSBundle.test_resourcesBundle URLForResource:@"basicITPDatabase" withExtension:@"db"];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:newFileURL.path]);
    [defaultFileManager copyItemAtPath:newFileURL.path toPath:fileURL.path error:nil];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:fileURL.path]);

    RetainPtr dataStoreConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);
    dataStoreConfiguration.get()._resourceLoadStatisticsDirectory = itpRootURL;
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    static bool doneFlag = false;
    [dataStore _getResourceLoadStatisticsDataSummary:^void(NSArray<_WKResourceLoadStatisticsThirdParty *> *thirdPartyData)
    {
        EXPECT_EQ(static_cast<int>([thirdPartyData count]), 1);
        NSEnumerator *thirdPartyDomains = [thirdPartyData objectEnumerator];

        _WKResourceLoadStatisticsThirdParty *thirdParty = [thirdPartyDomains nextObject];
        EXPECT_WK_STREQ(thirdParty.thirdPartyDomain, @"webkit.org");

        NSEnumerator *enumerator = [thirdParty.underFirstParties objectEnumerator];
        _WKResourceLoadStatisticsFirstParty *firstParty = [enumerator nextObject];

        EXPECT_WK_STREQ(firstParty.firstPartyDomain, @"apple.com");

        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
}

TEST(ResourceLoadStatistics, StoreSuspension)
{
    auto *sharedProcessPool = [WKProcessPool _sharedProcessPool];
    RetainPtr dataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]);
    auto customGeneralStorageDirectory = [NSURL fileURLWithPath:[NSString stringWithFormat:@"%@%@", dataStoreConfiguration.get().generalStorageDirectory.path, @"_Custom"]];
    RetainPtr dataStore1 = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);
    dataStoreConfiguration.get().generalStorageDirectory = customGeneralStorageDirectory;
    RetainPtr dataStore2 = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);

    [dataStore1 _setResourceLoadStatisticsEnabled:YES];
    [dataStore2 _setResourceLoadStatisticsEnabled:YES];

    RetainPtr configuration1 = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration1 setProcessPool: sharedProcessPool];
    configuration1.get().websiteDataStore = dataStore1.get();

    RetainPtr configuration2 = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration2 setProcessPool: sharedProcessPool];
    configuration2.get().websiteDataStore = dataStore2.get();

    RetainPtr webView1 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration1.get()]);
    RetainPtr webView2 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration2.get()]);

    [webView1 loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView1 _test_waitForDidFinishNavigation];

    [webView2 loadHTMLString:@"WebKit Test" baseURL:[NSURL URLWithString:@"http://webkit2.org"]];
    [webView2 _test_waitForDidFinishNavigation];

    __block bool doneFlag = false;
    [dataStore1 _sendNetworkProcessPrepareToSuspend:^{
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);

    [dataStore1 _sendNetworkProcessDidResume];
}

@interface ResourceLoadStatisticsSchemeHandler : NSObject <WKURLSchemeHandler>
@end

@implementation ResourceLoadStatisticsSchemeHandler

- (void)webView:(WKWebView *)webView startURLSchemeTask:(id <WKURLSchemeTask>)task
{
    NSString *response = nil;
    if ([task.request.URL.path isEqualToString:@"/fp-load-one"])
        response = @"<body><iframe src='resource-load-statistics://example1.com/tp-load'></iframe></body>";
    if ([task.request.URL.path isEqualToString:@"/fp-load-two"])
        response = @"<body><iframe src='resource-load-statistics://example2.com/tp-load'></iframe></body>";
    else if ([task.request.URL.path isEqualToString:@"/tp-load"])
        response = @"<body></body>";

    [task didReceiveResponse:adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"text/html" expectedContentLength:response.length textEncodingName:nil]).get()];
    [task didReceiveData:[response dataUsingEncoding:NSUTF8StringEncoding]];
    [task didFinish];
}

- (void)webView:(WKWebView *)webView stopURLSchemeTask:(id <WKURLSchemeTask>)task
{
}

@end

#if PLATFORM(MAC)
TEST(ResourceLoadStatistics, DataSummaryWithCachedProcess)
{
    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().processSwapsOnNavigation = YES;
    processPoolConfiguration.get().usesWebProcessCache = YES;
    processPoolConfiguration.get().processSwapsOnNavigationWithinSameNonHTTPFamilyProtocol = YES;
    processPoolConfiguration.get().prewarmsProcessesAutomatically = NO;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);

    EXPECT_GT([processPool _maximumSuspendedPageCount], 0u);
    EXPECT_GT([processPool _processCacheCapacity], 0u);

    auto *dataStore = [WKWebsiteDataStore defaultDataStore];
    [WKWebsiteDataStore _setCachedProcessSuspensionDelayForTesting:0];

    RetainPtr webViewConfiguration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [webViewConfiguration setProcessPool:processPool.get()];
    [webViewConfiguration setWebsiteDataStore:dataStore];

    RetainPtr handler = adoptNS([[ResourceLoadStatisticsSchemeHandler alloc] init]);

    const unsigned maxSuspendedPageCount = [processPool _maximumSuspendedPageCount];
    [webViewConfiguration setURLSchemeHandler:handler.get() forURLScheme:@"resource-load-statistics"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];

    for (unsigned i = 0; i < maxSuspendedPageCount + 1; i++) {
        RetainPtr request = adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:makeString("resource-load-statistics://www.domain-"_s, i, ".com"_s).createNSString().get()]).get()]);
        [webView loadRequest:request.get()];
        [delegate waitForDidFinishNavigation];

        EXPECT_EQ(i + 1, [processPool _webProcessCount]);
        EXPECT_EQ(i + 1, [processPool _webProcessCountIgnoringPrewarmedAndCached]);
        EXPECT_FALSE([processPool _hasPrewarmedWebProcess]);
    }
    
    RetainPtr request = adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:makeString("resource-load-statistics://www.domain-"_s, maxSuspendedPageCount + 1, ".com"_s).createNSString().get()]).get()]);
    [webView loadRequest:request.get()];
    [delegate waitForDidFinishNavigation];

    // This will timeout if waiting for IPC from a cached process.
    static bool doneFlag = false;
    [dataStore _getResourceLoadStatisticsDataSummary:^void(NSArray<_WKResourceLoadStatisticsThirdParty *> *thirdPartyData)
    {
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
    
    [WKWebsiteDataStore _setCachedProcessSuspensionDelayForTesting:30];
}
#endif

TEST(ResourceLoadStatistics, BackForwardPerPageData)
{
    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().processSwapsOnNavigationWithinSameNonHTTPFamilyProtocol = YES;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);

    auto *dataStore = [WKWebsiteDataStore defaultDataStore];
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);

    RetainPtr schemeHandler = adoptNS([[ResourceLoadStatisticsSchemeHandler alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setProcessPool:processPool.get()];
    [configuration setURLSchemeHandler:schemeHandler.get() forURLScheme:@"resource-load-statistics"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setNavigationDelegate:delegate.get()];

    static bool doneFlag = false;
    [dataStore _loadedSubresourceDomainsFor:webView.get() completionHandler:^(NSArray<NSString *> *domains) {
        EXPECT_EQ(static_cast<int>([domains count]), 0);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Seed the page with a third party.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"resource-load-statistics://fp1/fp-load-one"]]];
    [delegate waitForDidFinishNavigationAndLoadInSubframe];

    doneFlag = false;
    [dataStore _loadedSubresourceDomainsFor:webView.get() completionHandler:^(NSArray<NSString *> *domains) {
        EXPECT_EQ(static_cast<int>([domains count]), 1);
        if (domains.count != 1) {
            doneFlag = true;
            return;
        }
        EXPECT_WK_STREQ([domains objectAtIndex:0], @"example1.com");
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Navigate somewhere else and load a different third party.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"resource-load-statistics://fp2/fp-load-two"]]];
    [delegate waitForDidFinishNavigationAndLoadInSubframe];

    doneFlag = false;
    [dataStore _loadedSubresourceDomainsFor:webView.get() completionHandler:^(NSArray<NSString *> *domains) {
        EXPECT_EQ(static_cast<int>([domains count]), 1);
        if (domains.count != 1) {
            doneFlag = true;
            return;
        }
        EXPECT_WK_STREQ([domains objectAtIndex:0], @"example2.com");
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Go back, check for the cached third party example1.com.
    [webView goBack];
    [delegate waitForDidFinishNavigation];

    doneFlag = false;
    [dataStore _loadedSubresourceDomainsFor:webView.get() completionHandler:^(NSArray<NSString *> *domains) {
        EXPECT_EQ(static_cast<int>([domains count]), 1);
        if (domains.count != 1) {
            doneFlag = true;
            return;
        }
        EXPECT_WK_STREQ([domains objectAtIndex:0], @"example1.com");
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);

    // Go forward, check for the cached third party example2.com.
    [webView goForward];
    [delegate waitForDidFinishNavigation];

    doneFlag = false;
    [dataStore _loadedSubresourceDomainsFor:webView.get() completionHandler:^(NSArray<NSString *> *domains) {
        EXPECT_EQ(static_cast<int>([domains count]), 1);
        if (domains.count != 1) {
            doneFlag = true;
            return;
        }
        EXPECT_WK_STREQ([domains objectAtIndex:0], @"example2.com");
        doneFlag = true;
    }];
    
    TestWebKitAPI::Util::run(&doneFlag);
}

// FIXME when rdar://136535465 is resolved
TEST(ResourceLoadStatistics, DISABLED_MigrateDistinctDataFromTableWithMissingIndexes)
{
    auto *sharedProcessPool = [WKProcessPool _sharedProcessPool];

    auto defaultFileManager = [NSFileManager defaultManager];
    auto *dataStore = [WKWebsiteDataStore defaultDataStore];
    NSURL *itpRootURL = [[dataStore _configuration] _resourceLoadStatisticsDirectory];
    NSURL *fileURL = [itpRootURL URLByAppendingPathComponent:@"observations.db"];
    [defaultFileManager removeItemAtPath:itpRootURL.path error:nil];
    EXPECT_FALSE([defaultFileManager fileExistsAtPath:itpRootURL.path]);

    // Load an incorrect database schema with pre-seeded ITP data. In this case, it contains various entries of webkit.org and apple.com
    // repeatedly stored as subframes, subresources, and unique redirects. It also has them as repeated source and destination sites for PCM.
    // Once we add unique indexes, each entry should be migrated exactly once. Debug asserts when running the test will indicate failure.
    [defaultFileManager createDirectoryAtURL:itpRootURL withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *newFileURL = [NSBundle.test_resourcesBundle URLForResource:@"resourceLoadStatisticsMissingUniqueIndex" withExtension:@"db"];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:newFileURL.path]);
    [defaultFileManager copyItemAtPath:newFileURL.path toPath:fileURL.path error:nil];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:fileURL.path]);

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setProcessPool: sharedProcessPool];
    configuration.get().websiteDataStore = dataStore;

    // We need an active NetworkProcess to perform ResourceLoadStatistics operations.
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];

    __block bool doneFlag = false;
    // Check that the webkit.org is stored as appearing under apple.com exactly once.
    [dataStore _isRelationshipOnlyInDatabaseOnce:[NSURL URLWithString:@"http://apple.com"] thirdParty:[NSURL URLWithString:@"http://webkit.org"] completionHandler:^void(BOOL result) {
        EXPECT_TRUE(result);
        doneFlag = true;
    }];
    TestWebKitAPI::Util::run(&doneFlag);

    doneFlag = false;
    // Check that the apple.com is stored as appearing under webkit.org exactly once.
    [dataStore _isRelationshipOnlyInDatabaseOnce:[NSURL URLWithString:@"http://webkit.org"] thirdParty:[NSURL URLWithString:@"http://apple.com"] completionHandler:^void(BOOL result) {
        EXPECT_TRUE(result);
        doneFlag = true;
    }];

    TestWebKitAPI::Util::run(&doneFlag);
    
    // Clear pre-filled database.
    [defaultFileManager removeItemAtPath:itpRootURL.path error:nil];
}

static Vector<String> columnsForTable(WebCore::SQLiteDatabase& database, ASCIILiteral tableName)
{
    auto statement = database.prepareStatementSlow(makeString("PRAGMA table_info("_s, tableName, ')'));
    EXPECT_NOT_NULL(statement);

    Vector<String> columns;
    while (statement->step() == SQLITE_ROW)
        columns.append(statement->columnText(1));

    return columns;
}

TEST(ResourceLoadStatistics, DatabaseSchemeUpdate)
{
    RetainPtr dataStoreConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);

    NSError *error = nil;
    [[NSFileManager defaultManager] removeItemAtURL:dataStoreConfiguration.get()._resourceLoadStatisticsDirectory error:&error];
    EXPECT_NULL(error);
    bool createdDirectory = [[NSFileManager defaultManager] createDirectoryAtURL:dataStoreConfiguration.get()._resourceLoadStatisticsDirectory withIntermediateDirectories:YES attributes:nil error:&error];
    EXPECT_TRUE(createdDirectory);
    EXPECT_NULL(error);
    
    NSURL *targetURL = [dataStoreConfiguration.get()._resourceLoadStatisticsDirectory URLByAppendingPathComponent:@"observations.db"];
    auto database = makeUniqueRef<WebCore::SQLiteDatabase>();
    EXPECT_TRUE(database->open(targetURL.path));

    constexpr auto createObservedDomain = "CREATE TABLE ObservedDomains ("
        "domainID INTEGER PRIMARY KEY, registrableDomain TEXT NOT NULL UNIQUE ON CONFLICT FAIL, lastSeen REAL NOT NULL, "
        "hadUserInteraction INTEGER NOT NULL, mostRecentUserInteractionTime REAL NOT NULL, grandfathered INTEGER NOT NULL, "
        "isPrevalent INTEGER NOT NULL, isVeryPrevalent INTEGER NOT NULL, dataRecordsRemoved INTEGER NOT NULL,"
        "timesAccessedAsFirstPartyDueToUserInteraction INTEGER NOT NULL, timesAccessedAsFirstPartyDueToStorageAccessAPI INTEGER NOT NULL,"
        "isScheduledForAllButCookieDataRemoval INTEGER NOT NULL)"_s;

    EXPECT_TRUE(database->executeCommand(createObservedDomain));
    database->close();

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    __block bool done { false };
    [dataStore _setPrevalentDomain:[NSURL URLWithString:@"https://example.com/"] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    
    auto databaseAfterMigration = makeUniqueRef<WebCore::SQLiteDatabase>();
    EXPECT_TRUE(databaseAfterMigration->open(targetURL.path));
    auto columns = columnsForTable(databaseAfterMigration, "ObservedDomains"_s);
    databaseAfterMigration->close();
    EXPECT_WK_STREQ(columns.last(), "mostRecentWebPushInteractionTime");
}

// rdar://136525714
#if PLATFORM(MAC)
TEST(ResourceLoadStatistics, DISABLED_ClientEvaluatedJavaScriptDoesNotLogUserInteraction)
#else
TEST(ResourceLoadStatistics, ClientEvaluatedJavaScriptDoesNotLogUserInteraction)
#endif
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]).get()]);
    [configuration setWebsiteDataStore:dataStore.get()];
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
    [webView loadHTMLString:@"" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    __block bool done = false;
    [dataStore removeDataOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeResourceLoadStatistics] modifiedSince:[NSDate distantPast] completionHandler:^ {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    done = false;
    [webView evaluateJavaScript:@"" completionHandler:^(id value, NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    done = false;
    [dataStore fetchDataRecordsOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeResourceLoadStatistics] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
        EXPECT_EQ(records.count, 0u);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

// rdar://136525714
#if PLATFORM(MAC)
TEST(ResourceLoadStatistics, DISABLED_UserGestureLogsUserInteraction)
#else
TEST(ResourceLoadStatistics, UserGestureLogsUserInteraction)
#endif
{
    auto configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]).get()]);
    [configuration setWebsiteDataStore:dataStore.get()];
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration]);
    [webView loadHTMLString:@"" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView _test_waitForDidFinishNavigation];

    __block bool done = false;
    [dataStore removeDataOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeResourceLoadStatistics] modifiedSince:[NSDate distantPast] completionHandler:^ {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    done = false;
    [webView evaluateJavaScript:@"internals.withUserGesture(() => {});" completionHandler:^(id value, NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    done = false;
    [dataStore fetchDataRecordsOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeResourceLoadStatistics] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
        EXPECT_EQ(records.count, 1u);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(ResourceLoadStatistics, UserAgentStringForSite)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]).get()]);
    [configuration setWebsiteDataStore:dataStore.get()];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    auto userAgent = @"NotARealUserAgent";

    __block bool done = false;
    [dataStore _setUserAgentStringQuirkForTesting:@"webkit.org" withUserAgent:userAgent completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    delegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        EXPECT_WK_STREQ(action.request.allHTTPHeaderFields[@"User-Agent"], userAgent);
        decisionHandler(WKNavigationActionPolicyCancel);
        done = true;
    };
    [webView setNavigationDelegate:delegate.get()];

    [webView loadHTMLString:@"" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
    TestWebKitAPI::Util::run(&done);
    done = false;

    delegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        EXPECT_FALSE([action.request.allHTTPHeaderFields[@"User-Agent"] isEqual:userAgent]);
        decisionHandler(WKNavigationActionPolicyCancel);
        done = true;
    };
    [webView loadHTMLString:@"" baseURL:[NSURL URLWithString:@"http://not-webkit.org"]];
    TestWebKitAPI::Util::run(&done);
}

TEST(ResourceLoadStatistics, StorageAccessPromptSiteWithQuirk)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]).get()]);
    [configuration setWebsiteDataStore:dataStore.get()];

    [dataStore _setResourceLoadStatisticsEnabled:YES];

    __block bool done = false;
    [dataStore _clearResourceLoadStatistics:^(void) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [dataStore _setStorageAccessPromptQuirkForTesting:@"site1.example" withSubFrameDomains:[NSArray arrayWithObject:@"site2.example"] withTriggerPages:@[] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
    [webView loadHTMLString:@"" baseURL:[NSURL URLWithString:@"http://site1.example"]];
    [webView _test_waitForDidFinishNavigation];

    __block bool navigationDelegateDone = false;
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate setDidPromptForStorageAccess:^(WKWebView *, NSString *topFrameDomain, NSString *subFrameDomain, BOOL hasQuirk) {
        EXPECT_TRUE(hasQuirk);
        navigationDelegateDone = true;
    }];

    [webView setNavigationDelegate:navigationDelegate.get()];

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];

    [webView evaluateJavaScript:@"let iframe = document.createElement(\"iframe\"); iframe.src = \"https://www.site2.example\"; document.body.appendChild(iframe);" completionHandler:^(id value, NSError *error) {
        done = true;
    }];

    TestWebKitAPI::Util::run(&done);
    TestWebKitAPI::Util::run(&navigationDelegateDone);
}

TEST(ResourceLoadStatistics, StorageAccessPromptSiteWithTrigger)
{
    using namespace TestWebKitAPI;
    HTTPServer httpServer({
        { "/page1a"_s, { "<body>Done</body>"_s  } },
        { "/page2a"_s, { "<body>Done</body>"_s  } },
        { "/page3a"_s, { "<body>Done</body>"_s  } },
        { "/page1b"_s, { "<body><script>alert(\"Loaded\");</script></body>"_s  } },
        { "/page2b"_s, { "<body>iframe Body</body>"_s  } },
        { "/page1c"_s, { "<body><script>if (window.internals) { internals.withUserGesture(() => { document.requestStorageAccess(); }); document.body.innerText = \"Requesting storage access\"; } else document.body.innerText = \"Internals not present\";</script></body>"_s  } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);
    storeConfiguration.get().httpsProxy = [NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", httpServer.port()]];

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);

    [dataStore _setResourceLoadStatisticsEnabled:YES];

    __block bool done = false;
    [dataStore _clearResourceLoadStatistics:^(void) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [dataStore _setStorageAccessPromptQuirkForTesting:@"site1.example" withSubFrameDomains:[NSArray arrayWithObject:@"site2.example"] withTriggerPages:@[@"https://site1.example/page2a"] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    auto configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration setWebsiteDataStore:dataStore.get()];

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    __block bool gotRequestStorageAccessPanelForQuirksForDomain { false };
    uiDelegate.get().requestStorageAccessPanelForQuirksForDomain = ^(WKWebView *, NSString *, NSString *, NSDictionary<NSString *, NSArray<NSString *> *> *, void  (^completionHandler)(BOOL)) {
        gotRequestStorageAccessPanelForQuirksForDomain = true;
        completionHandler(NO);
    };

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration]);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    __block bool didReceiveStorageAccessPrompt = false;
    [navigationDelegate setDidPromptForStorageAccess:^(WKWebView *webview, NSString *topFrameDomain, NSString *subFrameDomain, BOOL hasQuirk) {
        if ([webView.get().URL.absoluteString isEqualToString:@"https://site1.example/page1a"] || [webView.get().URL.absoluteString isEqualToString:@"https://site1.example/page2a"])
            EXPECT_EQ(hasQuirk, YES);
        else
            EXPECT_EQ(hasQuirk, NO);
        didReceiveStorageAccessPrompt = true;
    }];

    __block bool resourceLoadStatisticsFinishedNavigation = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        resourceLoadStatisticsFinishedNavigation = true;
    };

    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site1.example/page1a"]]];

    Util::run(&resourceLoadStatisticsFinishedNavigation);
    resourceLoadStatisticsFinishedNavigation = false;

    [webView evaluateJavaScript:@"let iframe = document.createElement(\"iframe\"); iframe.src = \"https://site2.example/page1b\"; document.body.appendChild(iframe);" completionHandler:^(id value, NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    EXPECT_WK_STREQ([uiDelegate waitForAlert], @"Loaded");
    EXPECT_FALSE(gotRequestStorageAccessPanelForQuirksForDomain);
    didReceiveStorageAccessPrompt = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site1.example/page2a"]]];
    Util::run(&resourceLoadStatisticsFinishedNavigation);
    resourceLoadStatisticsFinishedNavigation = false;

    [webView evaluateJavaScript:@"let iframe = document.createElement(\"iframe\"); iframe.src = \"https://site2.example/page2b\"; document.body.appendChild(iframe);" completionHandler:^(id value, NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    TestWebKitAPI::Util::run(&didReceiveStorageAccessPrompt);
    EXPECT_TRUE(gotRequestStorageAccessPanelForQuirksForDomain);
    done = false;
    didReceiveStorageAccessPrompt = false;
    gotRequestStorageAccessPanelForQuirksForDomain = false;

    [dataStore _logUserInteraction:[NSURL URLWithString:@"https://site3.example/"] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site1.example/page3a"]]];
    Util::run(&resourceLoadStatisticsFinishedNavigation);
    resourceLoadStatisticsFinishedNavigation = false;

    [webView evaluateJavaScript:@"let iframe = document.createElement(\"iframe\"); iframe.src = \"https://site3.example/page1c\"; document.body.appendChild(iframe);" completionHandler:^(id value, NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    TestWebKitAPI::Util::run(&didReceiveStorageAccessPrompt);
    EXPECT_FALSE(gotRequestStorageAccessPanelForQuirksForDomain);
    done = false;
    didReceiveStorageAccessPrompt = false;
}

TEST(ResourceLoadStatistics, StorageAccessOnRedirectSitesWithOutQuirk)
{
    using namespace TestWebKitAPI;
    HTTPServer httpServer({
        { "http://site1.example/page1"_s, { "<body><script>let iframe = document.createElement(\"iframe\"); iframe.src = \"http://site2.example/page1\"; document.body.appendChild(iframe);</script></body>"_s  } },
        { "http://site2.example/page1"_s, { 302, {{ "Location"_s, "http://site3.example/page2"_s }}, "Redirecting"_s } },
        { "http://site3.example/page1"_s, { 200, {{ "Set-Cookie"_s, "exists=1;"_s }}, "Body"_s } },
        { "http://site3.example/page2"_s, { 200, {{ "Set-Cookie"_s, "exists=2;"_s }}, "Body"_s } },
        { "http://site3.example/page3"_s, { "<body>Done</body>"_s  } },
    });

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPProxyPort: @(httpServer.port()),
    }];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [configuration setWebsiteDataStore:dataStore.get()];
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    __block bool done = false;
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        decisionHandler(WKNavigationActionPolicyAllow);
        done = true;
    };

    __block bool resourceLoadStatisticsFinishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        resourceLoadStatisticsFinishedNavigation = true;
    };

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site3.example/page1"]]];
    TestWebKitAPI::Util::run(&done);
    Util::run(&resourceLoadStatisticsFinishedNavigation);
    done = false;
    resourceLoadStatisticsFinishedNavigation = false;

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"exists=1", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site1.example/page1"]]];
    TestWebKitAPI::Util::run(&done);
    Util::run(&resourceLoadStatisticsFinishedNavigation);
    done = false;
    resourceLoadStatisticsFinishedNavigation = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site3.example/page3"]]];
    TestWebKitAPI::Util::run(&done);
    Util::run(&resourceLoadStatisticsFinishedNavigation);
    done = false;

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"exists=1", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

// rdar://136524076
#if PLATFORM(MAC)
TEST(ResourceLoadStatistics, DISABLED_StorageAccessOnRedirectSitesWithQuirk)
#else
TEST(ResourceLoadStatistics, StorageAccessOnRedirectSitesWithQuirk)
#endif
{
    using namespace TestWebKitAPI;
    HTTPServer httpServer({
        { "http://site1.example/page1"_s, { "<body><script>let iframe = document.createElement(\"iframe\"); iframe.src = \"http://site2.example/page1\"; document.body.appendChild(iframe);</script></body>"_s  } },
        { "http://site1.example/page2"_s, { "<body><script>let iframe = document.createElement(\"iframe\"); iframe.src = \"http://site4.example/page1\"; document.body.appendChild(iframe);</script></body>"_s  } },
        { "http://site2.example/page1"_s, { 302, { { "Location"_s, "http://site3.example/page2"_s }}, "Redirecting"_s } },
        { "http://site3.example/page1"_s, { 200, {{ "Set-Cookie"_s, "exists=1;"_s }}, "Body"_s } },
        { "http://site3.example/page2"_s, { 200, {{ "Set-Cookie"_s, "exists=2;"_s }}, "Body"_s } },
        { "http://site3.example/page3"_s, { "<body>Done</body>"_s  } },
        { "http://site4.example/page1"_s, { 200, {{ "Set-Cookie"_s, "exists=1;"_s }}, "Body"_s } },
        { "http://site4.example/page2"_s, { "<body>Done</body>"_s  } },
    });

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPProxyPort: @(httpServer.port()),
    }];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [configuration setWebsiteDataStore:dataStore.get()];
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    [dataStore _clearResourceLoadStatistics:^(void) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    __block bool done = false;
    [dataStore _setStorageAccessPromptQuirkForTesting:@"site1.example" withSubFrameDomains:[NSArray arrayWithObjects:@"site2.example", @"site3.example", nil] withTriggerPages:@[] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [dataStore _grantStorageAccessForTesting:@"site1.example" withSubFrameDomains:[NSArray arrayWithObjects:@"site2.example", @"site3.example", nil] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        decisionHandler(WKNavigationActionPolicyAllow);
        done = true;
    };

    __block bool resourceLoadStatisticsFinishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        resourceLoadStatisticsFinishedNavigation = true;
    };

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site3.example/page1"]]];
    TestWebKitAPI::Util::run(&done);
    Util::run(&resourceLoadStatisticsFinishedNavigation);
    done = false;
    resourceLoadStatisticsFinishedNavigation = false;

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"exists=1", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site1.example/page1"]]];
    TestWebKitAPI::Util::run(&done);
    Util::run(&resourceLoadStatisticsFinishedNavigation);
    done = false;
    resourceLoadStatisticsFinishedNavigation = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site3.example/page3"]]];
    TestWebKitAPI::Util::run(&done);
    Util::run(&resourceLoadStatisticsFinishedNavigation);
    done = false;

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"exists=2", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site1.example/page2"]]];
    TestWebKitAPI::Util::run(&done);
    Util::run(&resourceLoadStatisticsFinishedNavigation);
    done = false;
    resourceLoadStatisticsFinishedNavigation = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site4.example/page2"]]];
    TestWebKitAPI::Util::run(&done);
    Util::run(&resourceLoadStatisticsFinishedNavigation);
    done = false;
    resourceLoadStatisticsFinishedNavigation = false;

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(ResourceLoadStatistics, BlockUnpartitionedThirdPartyCookies)
{
    using namespace TestWebKitAPI;
    HTTPServer httpServer({
        { "http://site1.example/load-resource"_s, { "<body><img src=\"http://site2.example/img.jpg\"></body>"_s  } },
        { "http://site2.example/page1"_s,         { "Body"_s } },
        { "http://site2.example/set-cookie"_s,    { 200, {{ "Set-Cookie"_s, "setBy=firstParty"_s }}, "Body"_s } },
        { "http://site2.example/img.jpg"_s,       { 200, {{ "Content-Type"_s, "image/jpg"_s }, { "Set-Cookie"_s, "setBy=Img"_s }}, ""_s } },
    });

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPProxyPort: @(httpServer.port()),
    }];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [configuration setWebsiteDataStore:dataStore.get()];
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    __block bool done = false;
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site2.example/page1"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site1.example/load-resource"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site2.example/page1"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site2.example/set-cookie"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"setBy=firstParty", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site1.example/load-resource"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site2.example/page1"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"setBy=firstParty", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
}

TEST(ResourceLoadStatistics, BlockUnpartitionedAndAllowPartitionedThirdPartyCookies)
{
    using namespace TestWebKitAPI;
    HTTPServer httpsServer({
        { "/load-img-resource"_s,       { "<body><img src=\"https://site2.example/img-with-cookies.jpg\"></body>"_s  } },
        { "/load-iframe"_s,             { "<body><iframe src=\"https://site2.example/img-with-cookies.jpg\"></body>"_s  } },
        { "/bodyPage"_s,                { "Body"_s } },
        { "/set-first-party-cookie"_s,  { 200, {{ "Set-Cookie"_s, "cookieSetBy1=firstParty"_s }, { "Set-Cookie"_s, "cookieSetBy2=firstParty"_s }}, "Body"_s } },
        { "/img-with-cookies.jpg"_s,    { 200, {{ "Content-Type"_s, "image/jpg"_s }, { "Set-Cookie"_s, "cookieSetBy1=Img"_s }, { "Set-Cookie"_s, "cookieSetBy2=Img;Secure;SameSite=None;Partitioned"_s }}, ""_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    storeConfiguration.get().httpsProxy = [NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", httpsServer.port()]];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [configuration setWebsiteDataStore:dataStore.get()];
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    __block bool done = false;
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site2.example/bodyPage"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site1.example/load-img-resource"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site2.example/bodyPage"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site2.example/set-first-party-cookie"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"cookieSetBy1=firstParty; cookieSetBy2=firstParty", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site1.example/load-img-resource"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site2.example/bodyPage"]]];
    [delegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.cookie" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(@"cookieSetBy1=firstParty; cookieSetBy2=firstParty", (NSString *)value);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
}

TEST(ResourceLoadStatistics, EnableResourceLoadStatisticsAfterNetworkProcessCreation)
{
    __block bool done = false;
    @autoreleasepool {
        // Create WebsiteDataStore to leave ITP data on disk.
        auto websiteDataStore = [WKWebsiteDataStore dataStoreForIdentifier:[[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00067"]];
        [websiteDataStore _setResourceLoadStatisticsEnabled:YES];
        [websiteDataStore removeDataOfTypes:[WKWebsiteDataStore _allWebsiteDataTypesIncludingPrivate]  modifiedSince:[NSDate distantPast] completionHandler:^ {
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);

        auto *sharedProcessPool = [WKProcessPool _sharedProcessPool];
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        configuration.get().processPool = sharedProcessPool;
        configuration.get().websiteDataStore = websiteDataStore;
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        [webView loadHTMLString:@"" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
        [webView _test_waitForDidFinishNavigation];

        done = false;
        [sharedProcessPool _seedResourceLoadStatisticsForTestingWithFirstParty:[NSURL URLWithString:@"http://webkit.org"] thirdParty:[NSURL URLWithString:@"http://evil.com"] shouldScheduleNotification:NO completionHandler: ^() {
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);

        done = false;
        [websiteDataStore _getResourceLoadStatisticsDataSummary:^(NSArray<_WKResourceLoadStatisticsThirdParty *> *thirdPartyData) {
            EXPECT_EQ([thirdPartyData count], 1u);
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);

        pid_t networkProcessIdentifier = [websiteDataStore _networkProcessIdentifier];
        EXPECT_NE(networkProcessIdentifier, 0);
        kill(networkProcessIdentifier, SIGKILL);
    }

    auto websiteDataStore1 = [WKWebsiteDataStore dataStoreForIdentifier:[[NSUUID alloc] initWithUUIDString:@"940e7729-738e-439f-a366-1a8719e23b2d"]];
    [websiteDataStore1 _setResourceLoadStatisticsEnabled:NO];
    auto websiteDataStore2 = [WKWebsiteDataStore dataStoreForIdentifier:[[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00067"]];
    [websiteDataStore2 _setResourceLoadStatisticsEnabled:NO];

    // Wait until new network process is launched.
    done = false;
    [websiteDataStore1 removeDataOfTypes:[WKWebsiteDataStore _allWebsiteDataTypesIncludingPrivate]  modifiedSince:[NSDate distantPast] completionHandler:^ {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    while (![websiteDataStore1 _networkProcessIdentifier])
        TestWebKitAPI::Util::spinRunLoop(10);

    [websiteDataStore2 _setResourceLoadStatisticsEnabled:YES];
    done = false;
    [websiteDataStore2 _getResourceLoadStatisticsDataSummary:^(NSArray<_WKResourceLoadStatisticsThirdParty *> *thirdPartyData) {
        EXPECT_EQ([thirdPartyData count], 1u);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(ResourceLoadStatistics, StorageAccessSupportMultipleSubFrameDomains)
{
    using namespace TestWebKitAPI;

    HTTPServer httpServer { HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();

            URL url { HTTPServer::parsePath(request).impl() };

            if (equal(url.string(), "/"_s)) {
                co_await connection.awaitableSend(HTTPResponse("<body></body>"_s).serialize());
                continue;
            }

            if (equal(url.string(), "/request-storage-access"_s)) {
                co_await connection.awaitableSend(HTTPResponse("<body><script>internals.withUserGesture(() => { document.body.innerText = \"User gesture\"; document.requestStorageAccess().then(() => { document.body.innerText = \"Granted access\"; alert(\"Granted\"); }) });</script>site page 1 iframe</body>"_s).serialize());
                continue;
            }

            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy };

    RetainPtr storeConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);
    storeConfiguration.get().httpsProxy = [NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", httpServer.port()]];

    auto configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [configuration setWebsiteDataStore:dataStore.get()];
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    __block bool done { false };
    [dataStore _clearResourceLoadStatistics:^(void) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [dataStore _logUserInteraction:[NSURL URLWithString:@"https://site2.example/"] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [dataStore _logUserInteraction:[NSURL URLWithString:@"https://site3.example/"] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [dataStore _setStorageAccessPromptQuirkForTesting:@"site1.example" withSubFrameDomains:[NSArray arrayWithObject:@"site2.example"] withTriggerPages:@[] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    __block bool gotRequestStorageAccessPanelForDomain { false };
    __block bool gotRequestStorageAccessPanelForQuirksForDomain { false };
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().requestStorageAccessPanelForDomain = ^(WKWebView *, NSString *subFrameDomain, NSString *topFrameDomain, void  (^completionHandler)(BOOL)) {
        EXPECT_NOT_NULL(subFrameDomain);
        EXPECT_NOT_NULL(subFrameDomain);
        EXPECT_WK_STREQ(@"site3.example", subFrameDomain);
        EXPECT_WK_STREQ(@"site1.example", topFrameDomain);
        gotRequestStorageAccessPanelForDomain = true;
        completionHandler(YES);
    };

    uiDelegate.get().requestStorageAccessPanelForQuirksForDomain = ^(WKWebView *, NSString *subFrameDomain, NSString *topFrameDomain, NSDictionary<NSString *, NSArray<NSString *> *> *quirkDomains, void  (^completionHandler)(BOOL)) {
        EXPECT_NOT_NULL(subFrameDomain);
        EXPECT_NOT_NULL(subFrameDomain);
        EXPECT_WK_STREQ(@"site2.example", subFrameDomain);
        EXPECT_WK_STREQ(@"site1.example", topFrameDomain);
        EXPECT_NOT_NULL(quirkDomains[topFrameDomain]);
        EXPECT_TRUE([quirkDomains[topFrameDomain] isKindOfClass:[NSArray class]]);
        EXPECT_NE([quirkDomains[topFrameDomain] indexOfObject:subFrameDomain], (NSUInteger) NSNotFound);
        gotRequestStorageAccessPanelForQuirksForDomain = true;
        completionHandler(YES);
    };

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site1.example/"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView setUIDelegate:uiDelegate.get()];

    [webView evaluateJavaScript:@"let iframeSite2 = document.createElement(\"iframe\"); iframeSite2.src = \"https://site2.example/request-storage-access\"; document.body.appendChild(iframeSite2); true" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
    TestWebKitAPI::Util::run(&gotRequestStorageAccessPanelForQuirksForDomain);
    EXPECT_FALSE(gotRequestStorageAccessPanelForDomain);
    gotRequestStorageAccessPanelForDomain = false;
    gotRequestStorageAccessPanelForQuirksForDomain = false;
    EXPECT_WK_STREQ([uiDelegate waitForAlert], @"Granted");

    [webView evaluateJavaScript:@"let iframeSite3 = document.createElement(\"iframe\"); iframeSite3.src = \"https://site3.example/request-storage-access\"; document.body.appendChild(iframeSite3); true" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
    TestWebKitAPI::Util::run(&gotRequestStorageAccessPanelForDomain);
    EXPECT_WK_STREQ([uiDelegate waitForAlert], @"Granted");
    EXPECT_FALSE(gotRequestStorageAccessPanelForQuirksForDomain);
    gotRequestStorageAccessPanelForDomain = false;
    gotRequestStorageAccessPanelForQuirksForDomain = false;
}

// rdar://136524076
#if PLATFORM(MAC)
TEST(ResourceLoadStatistics, DISABLED_StorageAccessGrantMultipleSubFrameDomains)
#else
TEST(ResourceLoadStatistics, StorageAccessGrantMultipleSubFrameDomains)
#endif
{
    using namespace TestWebKitAPI;

    auto headerFromRequest = [](const Vector<char>& request, const ASCIILiteral& headerPrefix) {
        StringView requestView(request.span());
        auto headerStart = requestView.find(headerPrefix);
        const auto headerLen = strlen(headerPrefix);
        if (headerStart == notFound)
            return ""_str;
        auto headerValueStart = headerStart + headerLen;
        auto headerEnd = requestView.find("\r\n"_s, headerValueStart);
        if (headerEnd == notFound)
            return ""_str;
        return requestView.substring(headerValueStart, headerEnd - headerValueStart).toStringWithoutCopying();
    };

    bool didSetSite2CookieHeader { false };
    bool didSendSite2CookieHeader { false };
    HTTPServer httpServer { HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();

            URL url { HTTPServer::parsePath(request).impl() };

            if (equal(url.string(), "/set-cookie"_s)) {
                co_await connection.awaitableSend(HTTPResponse({ { { "Set-Cookie"_s, "exists=1"_s } }, "<body></body>"_s }).serialize());
                didSetSite2CookieHeader = true;
                continue;
            }

            if (equal(url.string(), "/"_s)) {
                co_await connection.awaitableSend(HTTPResponse("<body></body>"_s).serialize());
                continue;
            }

            if (equal(url.string(), "/get-cookie"_s)) {
                co_await connection.awaitableSend(HTTPResponse("<body><script>alert(\"loaded\");</script>site page 1 iframe</body>"_s).serialize());
                continue;
            }

            if (equal(url.string(), "/get-cookie2"_s) && headerFromRequest(request, "Cookie: "_s) == "exists=1"_s) {
                didSendSite2CookieHeader = true;
                co_await connection.awaitableSend(HTTPResponse("<body><script>alert(\"loaded\");</script>site page 1 iframe</body>"_s).serialize());
                continue;
            }

            if (equal(url.string(), "/has-access"_s)) {
                co_await connection.awaitableSend(HTTPResponse("<body><script>document.hasStorageAccess().then((allowed) => alert(allowed), (denied) => alert(denied));</script></body>"_s).serialize());
                continue;
            }

            if (equal(url.string(), "/redirect"_s)) {
                co_await connection.awaitableSend(HTTPResponse({ 302, { { "Location"_s, "https://site3.example/has-access"_s } }, "Redirecting"_s }).serialize());
                continue;
            }

            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy };

    RetainPtr storeConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);
    storeConfiguration.get().httpsProxy = [NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", httpServer.port()]];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [configuration.get() setWebsiteDataStore:dataStore.get()];
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    __block bool done { false };
    [dataStore _clearResourceLoadStatistics:^(void) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [dataStore _logUserInteraction:[NSURL URLWithString:@"https://site2.example/"] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [dataStore _logUserInteraction:[NSURL URLWithString:@"https://site3.example/"] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    [dataStore _setStorageAccessPromptQuirkForTesting:@"site1.example" withSubFrameDomains:[NSArray arrayWithObjects:@"site2.example", @"site3.example", nil] withTriggerPages:@[] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    __block bool gotRequestStorageAccessPanelForQuirksForDomain { false };
    __block NSString *expectedTopFrameDomain;
    __block NSString *expectedSubFrameDomain;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().requestStorageAccessPanelForQuirksForDomain = ^(WKWebView *, NSString *subFrameDomain, NSString *topFrameDomain, NSDictionary<NSString *, NSArray<NSString *> *> *quirkDomains, void  (^completionHandler)(BOOL)) {
        EXPECT_NOT_NULL(expectedSubFrameDomain);
        EXPECT_NOT_NULL(expectedTopFrameDomain);
        EXPECT_NOT_NULL(subFrameDomain);
        EXPECT_NOT_NULL(subFrameDomain);
        EXPECT_WK_STREQ(expectedSubFrameDomain, subFrameDomain);
        EXPECT_WK_STREQ(expectedTopFrameDomain, topFrameDomain);
        EXPECT_NOT_NULL(quirkDomains[topFrameDomain]);
        EXPECT_TRUE([quirkDomains[topFrameDomain] isKindOfClass:[NSArray class]]);
        EXPECT_NE([quirkDomains[topFrameDomain] indexOfObject:subFrameDomain], (NSUInteger) NSNotFound);
        gotRequestStorageAccessPanelForQuirksForDomain = true;
        completionHandler(YES);
    };

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site2.example/set-cookie"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(didSetSite2CookieHeader);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site1.example/"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView setUIDelegate:uiDelegate.get()];

    expectedTopFrameDomain = @"site1.example";
    expectedSubFrameDomain = @"site2.example";
    [webView evaluateJavaScript:@"let iframeSite2 = document.createElement(\"iframe\"); iframeSite2.src = \"https://site2.example/get-cookie2\"; document.body.appendChild(iframeSite2); true" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
    TestWebKitAPI::Util::run(&gotRequestStorageAccessPanelForQuirksForDomain);
    gotRequestStorageAccessPanelForQuirksForDomain = false;
    EXPECT_WK_STREQ([uiDelegate waitForAlert], @"loaded");
    EXPECT_TRUE(didSendSite2CookieHeader);
    didSendSite2CookieHeader = false;

    [webView evaluateJavaScript:@"iframeSite2.contentWindow.location = \"https://site2.example/has-access\"; true" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
    EXPECT_WK_STREQ([uiDelegate waitForAlert], @"true");

    expectedTopFrameDomain = @"site1.example";
    expectedSubFrameDomain = @"site3.example";
    [webView evaluateJavaScript:@"let iframeSite3 = document.createElement(\"iframe\"); iframeSite3.src = \"https://site3.example/get-cookie\"; document.body.appendChild(iframeSite3); true" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
    TestWebKitAPI::Util::run(&gotRequestStorageAccessPanelForQuirksForDomain);
    gotRequestStorageAccessPanelForQuirksForDomain = false;
    EXPECT_WK_STREQ([uiDelegate waitForAlert], @"loaded");

    [webView evaluateJavaScript:@"iframeSite3.contentWindow.location = \"https://site3.example/has-access\"; true" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
    EXPECT_WK_STREQ([uiDelegate waitForAlert], @"true");

    expectedTopFrameDomain = @"site1.example";
    expectedSubFrameDomain = @"site3.example";
    [webView evaluateJavaScript:@"let iframeSite4 = document.createElement(\"iframe\"); iframeSite4.src = \"https://site4.example/get-cookie\"; document.body.appendChild(iframeSite4); true" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
    EXPECT_WK_STREQ([uiDelegate waitForAlert], @"loaded");
    EXPECT_FALSE(gotRequestStorageAccessPanelForQuirksForDomain);

    [webView evaluateJavaScript:@"iframeSite4.contentWindow.location = \"https://site4.example/has-access\"; true" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
    EXPECT_WK_STREQ([uiDelegate waitForAlert], @"false");

    [webView reload];
    [navigationDelegate waitForDidFinishNavigation];
    [webView evaluateJavaScript:@"let iframeSite2 = document.createElement(\"iframe\"); iframeSite2.src = \"https://site2.example/redirect\"; document.body.appendChild(iframeSite2); true" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
    EXPECT_WK_STREQ([uiDelegate waitForAlert], @"true");
    EXPECT_FALSE(didSendSite2CookieHeader);
    didSendSite2CookieHeader = false;
}

// Verify that hasStorageAccess calls its completionHandler even when the ITP
// database cannot be opened. Before the fix for rdar://171987676 the handler
// was dropped, which caused the JS promise to never settle.
TEST(ResourceLoadStatistics, HasStorageAccessWithDatabaseError)
{
    using namespace TestWebKitAPI;

    // Create a temp directory where observations.db is itself a *directory*,
    // which makes SQLiteDatabase::open() fail while the store object still
    // gets created. This forces ensureResourceStatisticsForRegistrableDomain
    // to return std::nullopt, exercising the error‐return path.
    auto *defaultFileManager = [NSFileManager defaultManager];
    NSURL *itpRootURL = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"HasStorageAccessWithDatabaseErrorTest"] isDirectory:YES];
    [defaultFileManager removeItemAtPath:itpRootURL.path error:nil];
    [defaultFileManager createDirectoryAtURL:[itpRootURL URLByAppendingPathComponent:@"observations.db"] withIntermediateDirectories:YES attributes:nil error:nil];

    HTTPServer httpServer({
        { "/"_s, { "<body></body>"_s } },
        { "/has-access"_s, { "<body><script>document.hasStorageAccess().then((result) => alert(result ? 'true' : 'false'), (error) => alert('error'));</script></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);
    storeConfiguration.get().httpsProxy = [NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", httpServer.port()]];
    storeConfiguration.get()._resourceLoadStatisticsDirectory = itpRootURL;

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    // Wait for the ResourceLoadStatisticsStore to be created on the
    // background queue. Without this synchronization point the store
    // may still be null when hasStorageAccess is called, which would
    // bypass the error path we want to exercise.
    __block bool done = false;
    [dataStore _clearResourceLoadStatistics:^(void) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setWebsiteDataStore:dataStore.get()];

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://site1.example/"]]];
    [navigationDelegate waitForDidFinishNavigation];

    done = false;
    [webView evaluateJavaScript:@"let iframe = document.createElement('iframe'); iframe.src = 'https://site2.example/has-access'; document.body.appendChild(iframe); true" completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    // Without the fix the completionHandler is dropped and this alert never
    // arrives, causing the test to time out.
    EXPECT_WK_STREQ([uiDelegate waitForAlert], @"false");

    [defaultFileManager removeItemAtPath:itpRootURL.path error:nil];
}

#if WK_HAVE_C_SPI

static constexpr NSTimeInterval oneWeek = 7 * 24 * 60 * 60;

// The cookie is set with a one year lifetime. Returns its remaining lifetime, or -1 if it was not stored.
static NSTimeInterval cnameCloakedCookieLifetime(ASCIILiteral firstPartyHost, ASCIILiteral subresourceHost, const char* cnameURL, bool debugMode)
{
    using namespace TestWebKitAPI;

    HTTPServer server({
        { "/"_s, { { { "Content-Type"_s, "text/html"_s } }, makeString("<img src='https://"_s, subresourceHost, "/cookie.png'>"_s) } },
        { "/cookie.png"_s, { { { "Content-Type"_s, "image/png"_s }, { "Set-Cookie"_s, "cnameCloakingTest=value; Max-Age=31536000; Secure; SameSite=None"_s } }, ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    [dataStore _setResourceLoadStatisticsDebugMode:debugMode];

    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:viewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    bool networkSessionReady = false;
    [dataStore fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeCookies] completionHandler:[&](NSArray<WKWebsiteDataRecord *> *) {
        networkSessionReady = true;
    }];
    Util::run(&networkSessionReady);

    bool cnameSet = false;
    WKRetainPtr cnameURLString = adoptWK(WKStringCreateWithUTF8CString(cnameURL));
    WKWebsiteDataStoreSetResourceLoadStatisticsThirdPartyCNAMEDomainForTesting((WKWebsiteDataStoreRef)dataStore.get(), cnameURLString.get(), &cnameSet, [](void* context) {
        *static_cast<bool*>(context) = true;
    });
    Util::run(&cnameSet);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"https://%s/", firstPartyHost.characters()]]]];
    [delegate waitForDidFinishNavigation];

    __block RetainPtr<NSHTTPCookie> storedCookie;
    __block bool gotCookies = false;
    [[dataStore httpCookieStore] getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
        for (NSHTTPCookie *cookie in cookies) {
            if ([cookie.name isEqualToString:@"cnameCloakingTest"])
                storedCookie = cookie;
        }
        gotCookies = true;
    }];
    Util::run(&gotCookies);

    if (!storedCookie)
        return -1;
    return [storedCookie expiresDate].timeIntervalSinceNow;
}

TEST(ResourceLoadStatistics, CNAMECloakingCapIsSkippedBetweenYouTubeAndGoogle)
{
    EXPECT_GT(cnameCloakedCookieLifetime("www.youtube.com"_s, "accounts.youtube.com"_s, "https://google.com/", false), oneWeek + 3600);
}

TEST(ResourceLoadStatistics, CNAMECloakingCapIsSkippedBetweenYouTubeAndGoogleInDebugMode)
{
    EXPECT_GT(cnameCloakedCookieLifetime("www.youtube.com"_s, "accounts.youtube.com"_s, "https://google.com/", true), oneWeek + 3600);
}

// Shows that the google.com CNAME reaches the network process, so the two tests above are not passing vacuously.
TEST(ResourceLoadStatistics, CNAMECloakingCapStillAppliesToOtherSitesWithAGoogleCNAME)
{
    auto lifetime = cnameCloakedCookieLifetime("www.example.com"_s, "sub.example.com"_s, "https://google.com/", false);
    EXPECT_GT(lifetime, 0);
    EXPECT_LE(lifetime, oneWeek);
}

TEST(ResourceLoadStatistics, CNAMECloakingCapStillAppliesToYouTubeWithAnotherCNAME)
{
    auto lifetime = cnameCloakedCookieLifetime("www.youtube.com"_s, "accounts.youtube.com"_s, "https://3rdpartytestwebkit.org/", false);
    EXPECT_GT(lifetime, 0);
    EXPECT_LE(lifetime, oneWeek);
}

TEST(ResourceLoadStatistics, CNAMECloakingCapStillAppliesToYouTubeWithAnotherCNAMEInDebugMode)
{
    auto lifetime = cnameCloakedCookieLifetime("www.youtube.com"_s, "accounts.youtube.com"_s, "https://3rdpartytestwebkit.org/", true);
    EXPECT_GT(lifetime, 0);
    EXPECT_LE(lifetime, oneWeek);
}

TEST(ResourceLoadStatistics, CNAMECloakingCapStillAppliesToOtherSites)
{
    auto lifetime = cnameCloakedCookieLifetime("www.example.com"_s, "sub.example.com"_s, "https://3rdpartytestwebkit.org/", false);
    EXPECT_GT(lifetime, 0);
    EXPECT_LE(lifetime, oneWeek);
}

#endif // WK_HAVE_C_SPI

#if PLATFORM(MAC)

// Some sites read the Google session from an accounts.google.com iframe. Once the user grants that
// iframe storage access, other pages on the site should get it without asking again, and so should
// pages loaded after a network process restart. On Mac the sign-in button quirk only runs in Safari,
// so the iframe requests access itself here.
static void checkGoogleStorageAccessReachesOtherPagesAndSurvivesRestart(NSString *loginPageURL, NSString *topFrameDomain, NSString *directoryPrefix)
{
    using namespace TestWebKitAPI;
    // The iframe's own load is checked rather than document.cookie. On SDKs without cookie partitioning
    // the web process blocks document.cookie on a new page before asking the network process, which is
    // where the cross-page grant lives. Nest checks the Google session over HTTP, so this is what matters.
    String iframeCookieHeader;
    HTTPServer server { HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/set-cookie"_s) {
                co_await connection.awaitableSend(HTTPResponse({ { { "Set-Cookie"_s, "auth=signedin; path=/; SameSite=None; Secure"_s } }, "cookie set"_s }).serialize());
                continue;
            }
            if (path == "/login"_s) {
                co_await connection.awaitableSend(HTTPResponse({ { { "Content-Type"_s, "text/html"_s } }, "<iframe src='https://accounts.google.com/iframe'></iframe>"_s }).serialize());
                continue;
            }
            if (path == "/iframe"_s) {
                StringView requestView { request.span() };
                constexpr auto cookiePrefix = "\r\nCookie: "_s;
                auto cookieStart = requestView.find(cookiePrefix);
                if (cookieStart == notFound)
                    iframeCookieHeader = emptyString();
                else {
                    cookieStart += cookiePrefix.length();
                    iframeCookieHeader = requestView.substring(cookieStart, requestView.find("\r\n"_s, cookieStart) - cookieStart).toString();
                }
                co_await connection.awaitableSend(HTTPResponse("iframe"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy };

    RetainPtr<NSURL> dataStoreRoot = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:[directoryPrefix stringByAppendingString:@"DataStore"]] isDirectory:YES];
    RetainPtr<NSURL> itpRoot = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:[directoryPrefix stringByAppendingString:@"ITP"]] isDirectory:YES];
    RetainPtr fileManager = [NSFileManager defaultManager];
    [fileManager removeItemAtURL:dataStoreRoot.get() error:nil];
    [fileManager removeItemAtURL:itpRoot.get() error:nil];
    [fileManager createDirectoryAtURL:dataStoreRoot.get() withIntermediateDirectories:YES attributes:nil error:nil];
    [fileManager createDirectoryAtURL:itpRoot.get() withIntermediateDirectories:YES attributes:nil error:nil];
    RetainPtr<NSURL> sourceDatabase = [NSBundle.test_resourcesBundle URLForResource:@"basicITPDatabase" withExtension:@"db"];
    [fileManager copyItemAtURL:sourceDatabase.get() toURL:[itpRoot URLByAppendingPathComponent:@"observations.db"] error:nil];

    RetainPtr dataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithDirectory:dataStoreRoot.get()]);
    dataStoreConfiguration.get()._resourceLoadStatisticsDirectory = itpRoot.get();
    [dataStoreConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration setWebsiteDataStore:dataStore.get()];

    __block unsigned promptCount = 0;
    __block RetainPtr expectedTopFrameDomain = topFrameDomain;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().requestStorageAccessPanelForDomain = ^(WKWebView *, NSString *subFrameDomain, NSString *topFrameDomain, void (^completionHandler)(BOOL)) {
        EXPECT_WK_STREQ(@"google.com", subFrameDomain);
        EXPECT_WK_STREQ(expectedTopFrameDomain.get(), topFrameDomain);
        ++promptCount;
        completionHandler(YES);
    };

    auto waitUntil = [](NS_NOESCAPE BOOL (^condition)(void)) {
        auto deadline = MonotonicTime::now() + 10_s;
        while (!condition()) {
            if (MonotonicTime::now() > deadline)
                return false;
            Util::runFor(50_ms);
        }
        return true;
    };

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    bool finishedNavigation = false;
    bool* finishedNavigationPointer = &finishedNavigation;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        *finishedNavigationPointer = true;
    };
    auto load = [&](NSString *urlString) -> RetainPtr<TestWKWebView> {
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        webView.get().navigationDelegate = navigationDelegate.get();
        webView.get().UIDelegate = uiDelegate.get();
        finishedNavigation = false;
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:urlString]]];
        if (!Util::runFor(&finishedNavigation, 10_s))
            return nullptr;
        return webView;
    };
    auto loadLoginPage = [&] -> RetainPtr<TestWKWebView> {
        RetainPtr webView = load(loginPageURL);
        if (!webView)
            return nullptr;
        bool iframeLoaded = waitUntil(^BOOL {
            return [[webView firstChildFrame].securityOrigin.host isEqualToString:@"accounts.google.com"];
        });
        if (!iframeLoaded)
            return nullptr;
        return webView;
    };
    auto iframeCookie = [](TestWKWebView *webView) -> RetainPtr<NSString> {
        return [webView stringByEvaluatingJavaScript:@"document.cookie" inFrame:[webView firstChildFrame]];
    };

    RetainPtr googleView = load(@"https://accounts.google.com/set-cookie");
    ASSERT_TRUE(googleView) << "load accounts.google.com/set-cookie";

    RetainPtr firstView = loadLoginPage();
    ASSERT_TRUE(firstView) << "load the login page and its iframe";
    EXPECT_WK_STREQ(iframeCookieHeader, "");
    EXPECT_WK_STREQ(iframeCookie(firstView.get()).get(), "");

    [firstView evaluateJavaScript:@"internals.withUserGesture(() => document.requestStorageAccess()); true" inFrame:[firstView firstChildFrame] completionHandler:nil];
    bool prompted = waitUntil(^BOOL {
        return promptCount == 1;
    });
    ASSERT_TRUE(prompted) << "storage access prompt for google.com";
    bool firstPageHasCookie = waitUntil(^BOOL {
        return [iframeCookie(firstView.get()) isEqualToString:@"auth=signedin"];
    });
    EXPECT_TRUE(firstPageHasCookie) << "requesting page";

    RetainPtr secondView = loadLoginPage();
    ASSERT_TRUE(secondView) << "load the second page";
    EXPECT_WK_STREQ(iframeCookieHeader, "auth=signedin");

    [dataStore _terminateNetworkProcess];

    // The test's cookie jar does not survive the restart, unlike the ITP database, so set the cookie
    // again. What matters is that the iframe can read it without requesting access again.
    RetainPtr googleViewAfterRestart = load(@"https://accounts.google.com/set-cookie");
    ASSERT_TRUE(googleViewAfterRestart) << "load accounts.google.com/set-cookie after the restart";

    // The new network process reads the saved grant from the ITP database asynchronously, so a page
    // loaded right after the restart can be too early. Retry a few times before failing.
    iframeCookieHeader = { };
    for (unsigned attempt = 0; attempt < 5 && iframeCookieHeader != "auth=signedin"_s; ++attempt) {
        RetainPtr afterRestartView = loadLoginPage();
        ASSERT_TRUE(afterRestartView) << "load after the network process restart";
    }
    EXPECT_WK_STREQ(iframeCookieHeader, "auth=signedin");
    EXPECT_EQ(promptCount, 1u);
}

// rdar://73582895
TEST(ResourceLoadStatistics, NestGoogleStorageAccessReachesOtherPagesAndSurvivesRestart)
{
    checkGoogleStorageAccessReachesOtherPagesAndSurvivesRestart(@"https://home.nest.com/login", @"nest.com", @"NestGoogleStorageAccess");
}

// rdar://188122325: YouTube's passive ServiceLogin check runs in an accounts.google.com iframe with no
// user gesture, so it only gets Google's cookies from a grant that already covers every youtube.com page.
TEST(ResourceLoadStatistics, YouTubeGoogleStorageAccessReachesOtherPagesAndSurvivesRestart)
{
    checkGoogleStorageAccessReachesOtherPagesAndSurvivesRestart(@"https://www.youtube.com/login", @"youtube.com", @"YouTubeGoogleStorageAccess");
}

#endif // PLATFORM(MAC)

#if WK_HAVE_C_SPI

// Resource load statistics, and so data removal, only run in persistent sessions.
static RetainPtr<WKWebsiteDataStore> createDataStoreForScriptWrittenStorageRemovalTest(const TestWebKitAPI::HTTPServer& server)
{
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPProxyPort: @(server.port()),
    }];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    return dataStore;
}

// Creating the web view adds its page to the data store, which is where the store reads the page's
// FilterLinkDecorationByDefaultEnabled preference.
static RetainPtr<TestWKWebView> createWebViewForScriptWrittenStorageRemovalTest(WKWebsiteDataStore *dataStore, BOOL filterLinkDecorationByDefault)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setWebsiteDataStore:dataStore];
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"FilterLinkDecorationByDefaultEnabled"]) {
            [[configuration preferences] _setEnabled:filterLinkDecorationByDefault forFeature:feature];
            break;
        }
    }
    return adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100) configuration:configuration.get()]);
}

static void removeAllWebsiteDataAndStatistics(WKWebsiteDataStore *dataStore)
{
    bool done = false;
    [dataStore removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:[&] {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    done = false;
    [dataStore _clearResourceLoadStatistics:[&] {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

// Writes localStorage for site.example, makes its user interaction expire, processes statistics, and returns whether
// site.example still has localStorage.
static bool siteHasLocalStorageAfterStatisticsProcessing(WKWebsiteDataStore *dataStore, TestWKWebView *webView)
{
    using namespace TestWebKitAPI;

    // The persistent data store's directories are shared with other tests. Clear them after the web views are created,
    // so the network session is created with the policy that the data store's first page decided.
    removeAllWebsiteDataAndStatistics(dataStore);

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://site.example/write"]]];
    [delegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"value", [webView stringByEvaluatingJavaScript:@"localStorage.getItem('test')"]);

    auto dataStoreRef = (__bridge WKWebsiteDataStoreRef)dataStore;
    auto markDone = [](void* context) {
        *static_cast<bool*>(context) = true;
    };

    // Matches the layout tests: use the testing removal window, and give site.example user interaction that has
    // expired, so the general removal policy would remove its script-written storage.
    bool done = false;
    WKWebsiteDataStoreSetResourceLoadStatisticsFirstPartyWebsiteDataRemovalModeForTesting(dataStoreRef, true, &done, markDone);
    Util::run(&done);

    done = false;
    WKRetainPtr host = adoptWK(WKStringCreateWithUTF8CString("http://site.example"));
    WKWebsiteDataStoreSetStatisticsExpiredStatistic(dataStoreRef, host.get(), 30, true, false, false, &done, markDone);
    Util::run(&done);

    WKWebsiteDataStoreSetStatisticsMinimumTimeBetweenDataRecordsRemoval(dataStoreRef, 3600);

    done = false;
    [dataStore _processStatisticsAndDataRecords:[&] {
        done = true;
    }];
    Util::run(&done);

    done = false;
    bool hasLocalStorage = false;
    [dataStore fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeLocalStorage] completionHandler:[&](NSArray<WKWebsiteDataRecord *> *records) {
        for (WKWebsiteDataRecord *record in records) {
            if ([record.displayName isEqualToString:@"site.example"])
                hasLocalStorage = true;
        }
        done = true;
    }];
    Util::run(&done);

    removeAllWebsiteDataAndStatistics(dataStore);
    return hasLocalStorage;
}

static TestWebKitAPI::HTTPServer scriptWrittenStorageRemovalTestServer()
{
    return TestWebKitAPI::HTTPServer({
        { "http://site.example/write"_s, { "<script>localStorage.setItem('test', 'value')</script>"_s } },
    });
}

TEST(ResourceLoadStatistics, ScriptWrittenStorageRemovedWithoutFilterLinkDecorationByDefault)
{
    auto server = scriptWrittenStorageRemovalTestServer();
    RetainPtr dataStore = createDataStoreForScriptWrittenStorageRemovalTest(server);
    RetainPtr webView = createWebViewForScriptWrittenStorageRemovalTest(dataStore.get(), NO);

    EXPECT_FALSE(siteHasLocalStorageAfterStatisticsProcessing(dataStore.get(), webView.get()));
}

TEST(ResourceLoadStatistics, ScriptWrittenStorageRetainedWithFilterLinkDecorationByDefault)
{
    auto server = scriptWrittenStorageRemovalTestServer();
    RetainPtr dataStore = createDataStoreForScriptWrittenStorageRemovalTest(server);
    RetainPtr webView = createWebViewForScriptWrittenStorageRemovalTest(dataStore.get(), YES);

    EXPECT_TRUE(siteHasLocalStorageAfterStatisticsProcessing(dataStore.get(), webView.get()));
}

TEST(ResourceLoadStatistics, ScriptWrittenStorageRemovalDecidedByFirstWebViewInDataStore)
{
    auto server = scriptWrittenStorageRemovalTestServer();
    RetainPtr dataStore = createDataStoreForScriptWrittenStorageRemovalTest(server);
    RetainPtr firstWebView = createWebViewForScriptWrittenStorageRemovalTest(dataStore.get(), YES);

    // A later page with the opposite preference must not change the data store's policy.
    RetainPtr secondWebView = createWebViewForScriptWrittenStorageRemovalTest(dataStore.get(), NO);

    EXPECT_TRUE(siteHasLocalStorageAfterStatisticsProcessing(dataStore.get(), secondWebView.get()));
}

// google.com and site.example are prevalent and their last user interaction has expired, so ITP would remove all
// their cookies. Returns the domains that still have a cookie after statistics processing.
static HashSet<String> cookieDomainsAfterRemovalOfExpiredPrevalentDomains(bool logYouTubeInteraction)
{
    using namespace TestWebKitAPI;

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setWebsiteDataStore:dataStore.get()];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100) configuration:configuration.get()]);
    removeAllWebsiteDataAndStatistics(dataStore.get());

    for (NSString *domain in @[ @".google.com", @".youtube.com", @".site.example" ]) {
        bool done = false;
        RetainPtr cookie = [NSHTTPCookie cookieWithProperties:@{
            NSHTTPCookieName: @"SID",
            NSHTTPCookieValue: @"1",
            NSHTTPCookieDomain: domain,
            NSHTTPCookiePath: @"/",
            NSHTTPCookieExpires: [NSDate dateWithTimeIntervalSinceNow:3600],
        }];
        [[dataStore httpCookieStore] setCookie:cookie.get() completionHandler:[&] {
            done = true;
        }];
        Util::run(&done);
    }

    auto dataStoreRef = (__bridge WKWebsiteDataStoreRef)dataStore.get();
    auto markDone = [](void* context) {
        *static_cast<bool*>(context) = true;
    };
    for (const char* host : { "https://google.com", "https://site.example" }) {
        bool done = false;
        WKRetainPtr hostString = adoptWK(WKStringCreateWithUTF8CString(host));
        WKWebsiteDataStoreSetStatisticsExpiredStatistic(dataStoreRef, hostString.get(), 30, true, false, true, &done, markDone);
        Util::run(&done);
    }

    if (logYouTubeInteraction) {
        bool done = false;
        [dataStore _logUserInteraction:[NSURL URLWithString:@"https://youtube.com/"] completionHandler:[&] {
            done = true;
        }];
        Util::run(&done);
    }

    bool done = false;
    [dataStore _processStatisticsAndDataRecords:[&] {
        done = true;
    }];
    Util::run(&done);

    done = false;
    HashSet<String> domains;
    [[dataStore httpCookieStore] getAllCookies:[&](NSArray<NSHTTPCookie *> *cookies) {
        for (NSHTTPCookie *cookie in cookies)
            domains.add(cookie.domain);
        done = true;
    }];
    Util::run(&done);

    removeAllWebsiteDataAndStatistics(dataStore.get());
    return domains;
}

TEST(ResourceLoadStatistics, YouTubeInteractionKeepsGoogleCookies)
{
    auto domains = cookieDomainsAfterRemovalOfExpiredPrevalentDomains(true);
    EXPECT_TRUE(domains.contains(".google.com"_s));
    EXPECT_TRUE(domains.contains(".youtube.com"_s));
    EXPECT_FALSE(domains.contains(".site.example"_s));
}

TEST(ResourceLoadStatistics, GoogleCookiesRemovedWithoutYouTubeInteraction)
{
    auto domains = cookieDomainsAfterRemovalOfExpiredPrevalentDomains(false);
    EXPECT_FALSE(domains.contains(".google.com"_s));
    EXPECT_TRUE(domains.contains(".youtube.com"_s));
    EXPECT_FALSE(domains.contains(".site.example"_s));
}

#endif // WK_HAVE_C_SPI
