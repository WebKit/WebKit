/*
 * Copyright (C) 2019-2021 Apple Inc. All rights reserved.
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
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebCore/SQLiteDatabase.h>
#import <WebCore/SQLiteStatement.h>
#import <WebKit/WKContentWorldConfiguration.h>
#import <WebKit/WKContentWorldPrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebsiteDataRecordPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/WebKit.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKWebsiteDataSize.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <WebKit/_WKWebsiteDataStoreDelegate.h>
#import <wtf/MonotonicTime.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/text/WTFString.h>

static RetainPtr<NSURLCredential> persistentCredential;
static bool usePersistentCredentialStorage = false;

@interface NavigationTestDelegate : NSObject <WKNavigationDelegate>
@end

@implementation NavigationTestDelegate {
    bool _hasFinishedNavigation;
    bool _isFirstChallenge;
}

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;

    _hasFinishedNavigation = false;
    _isFirstChallenge = true;

    return self;
}

- (void)waitForDidFinishNavigation
{
    TestWebKitAPI::Util::run(&_hasFinishedNavigation);
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    _hasFinishedNavigation = true;
}

- (void)webView:(WKWebView *)webView didReceiveAuthenticationChallenge:(NSURLAuthenticationChallenge *)challenge completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))completionHandler
{
    if (_isFirstChallenge) {
        _isFirstChallenge = false;
        persistentCredential = adoptNS([[NSURLCredential alloc] initWithUser:@"username" password:@"password" persistence:(usePersistentCredentialStorage ? NSURLCredentialPersistencePermanent: NSURLCredentialPersistenceForSession)]);
        return completionHandler(NSURLSessionAuthChallengeUseCredential, persistentCredential.get());
    }
    return completionHandler(NSURLSessionAuthChallengeUseCredential, nil);
}
@end

@interface WKWebsiteDataStoreMessageHandler : NSObject <WKScriptMessageHandler>
@end

@implementation WKWebsiteDataStoreMessageHandler

- (void)userContentController:(WKUserContentController *)userContentController didReceiveScriptMessage:(WKScriptMessage *)message
{
    receivedScriptMessage = true;
    lastScriptMessage = message;
}

@end

@interface WKWebsiteDataStoreTotalQuotaDelegate : NSObject<_WKWebsiteDataStoreDelegate>
- (NSArray<NSString *> *)lastEvictedDomains;
- (void)waitForDataEviction;
@end

@implementation WKWebsiteDataStoreTotalQuotaDelegate {
    bool _evicted;
    RetainPtr<NSArray<NSString *>> _lastEvictedDomains;
}

- (NSArray<NSString *> *)lastEvictedDomains
{
    return _lastEvictedDomains.get();
}

- (void)waitForDataEviction
{
    TestWebKitAPI::Util::run(&_evicted);
    _evicted = false;
}

- (void)didEvictDataForDomains:(NSArray<NSString *> *)domains
{
    _lastEvictedDomains = domains;
    _evicted = true;
}
@end

namespace TestWebKitAPI {

static RetainPtr<NSArray<NSString *>> triggerTimeBasedEviction(_WKWebsiteDataStoreConfiguration *configuration)
{
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:configuration]);
    RetainPtr delegate = adoptNS([[WKWebsiteDataStoreTotalQuotaDelegate alloc] init]);
    dataStore.get()._delegate = delegate.get();
    RetainPtr webViewConfig = adoptNS([[WKWebViewConfiguration alloc] init]);
    [webViewConfig setWebsiteDataStore:dataStore.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfig.get()]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];
    [delegate waitForDataEviction];
    return [delegate.get().lastEvictedDomains sortedArrayUsingSelector:@selector(compare:)];
}

TEST(WKWebsiteDataStore, RemoveAndFetchData)
{
    RetainPtr defaultDataStore = [WKWebsiteDataStore defaultDataStore];
    readyToContinue = false;
    [defaultDataStore removeDataOfTypes:[WKWebsiteDataStore _allWebsiteDataTypesIncludingPrivate] modifiedSince:[NSDate distantPast] completionHandler:^() {
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);
    
    readyToContinue = false;
    [defaultDataStore fetchDataRecordsOfTypes:[WKWebsiteDataStore _allWebsiteDataTypesIncludingPrivate] completionHandler:^(NSArray<WKWebsiteDataRecord *> *dataRecords) {
        EXPECT_EQ(0u, dataRecords.count);
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);
}

TEST(WKWebsiteDataStore, RemoveEphemeralData)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:[WKWebsiteDataStore nonPersistentDataStore]];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadTestPageNamed:@"simple"];
    __block bool done = false;
    [[configuration websiteDataStore] removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler: ^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

static constexpr auto mainBytes = R"SWRESOURCE(
<script>
function log(message)
{
    window.webkit.messageHandlers.testHandler.postMessage(message);
}

function installServiceWorker()
{
    navigator.serviceWorker.register('/sw.js').then((registration) => {
        const worker = registration.installing ? registration.installing : registration.active;
        worker.postMessage('Hello');
    }).catch((error) => {
        log('register() failed with: ' + error);
    });
}

navigator.serviceWorker.addEventListener('message', function(event) {
    log('Message from ServiceWorker: ' + event.data);
});

installServiceWorker();
</script>
)SWRESOURCE"_s;

static constexpr auto scriptBytes = R"SWRESOURCE(
async function cacheResources(resources)
{
    const cache = await caches.open("v1");
    await cache.addAll(resources);
}

self.addEventListener('message', (event) => {
    event.source.postMessage(event.data);
});

self.addEventListener('install', (event) => {
    event.waitUntil(cacheResources(["/cached_1.html", "/cached_2.html", "/cached_3.html", "/cached_4.html", "/cached_5.html"]));
});
)SWRESOURCE"_s;

TEST(WKWebsiteDataStore, RemoveDataWaitUntilWebProcessesExit)
{
    readyToContinue = false;
    [[WKWebsiteDataStore defaultDataStore] removeDataOfTypes:[WKWebsiteDataStore _allWebsiteDataTypesIncludingPrivate] modifiedSince:[NSDate distantPast] completionHandler:^() {
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);

    TestWebKitAPI::HTTPServer server({
        { "/"_s, { mainBytes } },
        { "/sw.js"_s, { { { "Content-Type"_s, "application/javascript"_s } }, scriptBytes } },
        { "/cached_1.html"_s, { "hi"_s } },
        { "/cached_2.html"_s, { "hi"_s } },
        { "/cached_3.html"_s, { "hi"_s } },
        { "/cached_4.html"_s, { "hi"_s } },
        { "/cached_5.html"_s, { "hi"_s } }
    });
    [WKWebsiteDataStore _allowWebsiteDataRecordsForAllOrigins];

    RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    receivedScriptMessage = false;
    [webView loadRequest:server.request()];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ(@"Message from ServiceWorker: Hello", [lastScriptMessage body]);

    // Service worker process may keep requesting resources after page closes.
    [webView _close];
    webView = nullptr;

    // Service worker process will be shut down.
    readyToContinue = false;
    [[configuration websiteDataStore] removeDataOfTypes:[WKWebsiteDataStore _allWebsiteDataTypesIncludingPrivate] modifiedSince:[NSDate distantPast] completionHandler: ^{
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);

    readyToContinue = false;
    [[configuration websiteDataStore] fetchDataRecordsOfTypes:[WKWebsiteDataStore _allWebsiteDataTypesIncludingPrivate] completionHandler:^(NSArray<WKWebsiteDataRecord *> *dataRecords) {
        EXPECT_EQ(dataRecords.count, 0u);
        for (WKWebsiteDataRecord* record in dataRecords) {
            for (NSString *type in record.dataTypes)
                NSLog(@"Unexpected record with type: [%@]", type);
        }
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);

    // Ensure service worker can be installed again.
    webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    receivedScriptMessage = false;
    [webView loadRequest:server.request()];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ(@"Message from ServiceWorker: Hello", [lastScriptMessage body]);
}

static constexpr auto sharedWorkerMainBytes = R"SWRESOURCE(
<!DOCTYPE html>
<script>
function startWorker()
{
    return new Promise(resolve => {
        window.worker = new SharedWorker('/shared-worker.js');
        window.worker.port.onmessage = event => resolve(event.data);
    });
}
</script>
)SWRESOURCE"_s;

static constexpr auto sharedWorkerScriptBytes = R"SWRESOURCE(
onconnect = event => event.ports[0].postMessage('connected');
)SWRESOURCE"_s;

TEST(WKWebsiteDataStore, RemoveDataDoesNotWaitForSharedWorkerProcessInUse)
{
    // Worker is cross-origin isolated, so it runs in a different process from the page.
    HTTPServer server({
        { "/"_s, { sharedWorkerMainBytes } },
        { "/shared-worker.js"_s, { { { "Content-Type"_s, "application/javascript"_s }, { "Cross-Origin-Embedder-Policy"_s, "require-corp"_s } }, sharedWorkerScriptBytes } }
    });

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setWebsiteDataStore:[WKWebsiteDataStore nonPersistentDataStore]];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadRequest:server.request()];
    EXPECT_WK_STREQ(@"connected", [webView objectByCallingAsyncFunction:@"return await startWorker()" withArguments:@{ }]);

    // Page is still open, so removal should not wait for the shared worker process to exit.
    __block bool done = false;
    auto start = MonotonicTime::now();
    [[configuration websiteDataStore] removeDataOfTypes:[WKWebsiteDataStore _allWebsiteDataTypesIncludingPrivate] modifiedSince:[NSDate distantPast] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    EXPECT_LT((MonotonicTime::now() - start).seconds(), 2.0);
}

static constexpr auto failedSharedWorkerMainBytes = R"SWRESOURCE(
<!DOCTYPE html>
<script>
async function startFailingWorker()
{
    await navigator.serviceWorker.register('/sw.js');
    await navigator.serviceWorker.ready;
    return new Promise(resolve => new SharedWorker('/not-a-script.html').onerror = () => resolve('error'));
}
</script>
)SWRESOURCE"_s;

TEST(WKWebsiteDataStore, RemoveDataDoesNotWaitForSharedWorkerThatFailedToLoad)
{
    HTTPServer server({
        { "/"_s, { failedSharedWorkerMainBytes } },
        { "/not-a-script.html"_s, { { { "Content-Type"_s, "text/html"_s } }, "not a script"_s } },
        { "/sw.js"_s, { { { "Content-Type"_s, "application/javascript"_s } }, "onfetch = event => event.respondWith(fetch(event.request));"_s } }
    });

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setWebsiteDataStore:[WKWebsiteDataStore nonPersistentDataStore]];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadRequest:server.request()];
    EXPECT_WK_STREQ(@"error", [webView objectByCallingAsyncFunction:@"return await startFailingWorker()" withArguments:@{ }]);

    __block bool done = false;
    auto start = MonotonicTime::now();
    [[configuration websiteDataStore] removeDataOfTypes:[NSSet setWithObject:WKWebsiteDataTypeServiceWorkerRegistrations] modifiedSince:[NSDate distantPast] completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    EXPECT_LT((MonotonicTime::now() - start).seconds(), 2.0);
}

TEST(WKWebsiteDataStore, FetchNonPersistentCredentials)
{
    HTTPServer server(HTTPServer::respondWithChallengeThenOK);
    
    usePersistentCredentialStorage = false;
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    auto websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    [configuration setWebsiteDataStore:websiteDataStore];
    RetainPtr navigationDelegate = adoptNS([[NavigationTestDelegate alloc] init]);
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/", server.port()]]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block bool done = false;
    [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeCredentials] completionHandler:^(NSArray<WKWebsiteDataRecord *> *dataRecords) {
        int credentialCount = dataRecords.count;
        ASSERT_EQ(credentialCount, 1);
        for (WKWebsiteDataRecord *record in dataRecords)
            ASSERT_TRUE([[record displayName] isEqualToString:@"127.0.0.1"]);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(WKWebsiteDataStore, FetchPersistentCredentials)
{
    HTTPServer server(HTTPServer::respondWithChallengeThenOK);

    usePersistentCredentialStorage = true;
    auto websiteDataStore = [WKWebsiteDataStore defaultDataStore];
    RetainPtr navigationDelegate = adoptNS([[NavigationTestDelegate alloc] init]);
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    // Make sure no credential left by previous tests.
    RetainPtr protectionSpace = adoptNS([[NSURLProtectionSpace alloc] initWithHost:@"127.0.0.1" port:server.port() protocol:NSURLProtectionSpaceHTTP realm:@"testrealm" authenticationMethod:NSURLAuthenticationMethodHTTPBasic]);
    [[webView configuration].processPool _clearPermanentCredentialsForProtectionSpace:protectionSpace.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/", server.port()]]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Terminate the network process to clear any session-level credential copies that
    // NSURLSession may have cached during authentication. The subsequent fetch will start
    // a fresh network process that only sees the permanent credential in the keychain.
    [websiteDataStore _terminateNetworkProcess];

    __block bool done = false;
    [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeCredentials] completionHandler:^(NSArray<WKWebsiteDataRecord *> *dataRecords) {
        int credentialCount = dataRecords.count;
        EXPECT_EQ(credentialCount, 0);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    // Clear persistent credentials created by this test.
    [[webView configuration].processPool _clearPermanentCredentialsForProtectionSpace:protectionSpace.get()];
}

TEST(WKWebsiteDataStore, RemoveNonPersistentCredentials)
{
    HTTPServer server(HTTPServer::respondWithChallengeThenOK);

    usePersistentCredentialStorage = false;
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    auto websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    [configuration setWebsiteDataStore:websiteDataStore];
    RetainPtr navigationDelegate = adoptNS([[NavigationTestDelegate alloc] init]);
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/", server.port()]]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block bool done = false;
    __block RetainPtr<WKWebsiteDataRecord> expectedRecord;
    [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeCredentials] completionHandler:^(NSArray<WKWebsiteDataRecord *> *dataRecords) {
        int credentialCount = dataRecords.count;
        ASSERT_GT(credentialCount, 0);
        for (WKWebsiteDataRecord *record in dataRecords) {
            auto name = [record displayName];
            if ([name isEqualToString:@"127.0.0.1"]) {
                expectedRecord = record;
                break;
            }
        }
        EXPECT_TRUE(expectedRecord);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    done = false;
    [websiteDataStore removeDataOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeCredentials] forDataRecords:@[expectedRecord.get()] completionHandler:^(void) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    done = false;
    [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeCredentials] completionHandler:^(NSArray<WKWebsiteDataRecord *> *dataRecords) {
        bool foundLocalHostRecord = false;
        for (WKWebsiteDataRecord *record in dataRecords) {
            auto name = [record displayName];
            if ([name isEqualToString:@"127.0.0.1"]) {
                foundLocalHostRecord = true;
                break;
            }
        }
        EXPECT_FALSE(foundLocalHostRecord);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(WebKit, SettingNonPersistentDataStorePathsThrowsException)
{
    RetainPtr configuration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);

    auto shouldThrowExceptionWhenUsed = [](Function<void(void)>&& modifier) {
        @try {
            modifier();
            EXPECT_TRUE(false);
        } @catch (NSException *exception) {
            EXPECT_WK_STREQ(NSInvalidArgumentException, exception.name);
        }
    };

    NSURL *fileURL = [NSURL fileURLWithPath:@"/tmp"];

    shouldThrowExceptionWhenUsed([&] {
        [configuration _setWebStorageDirectory:fileURL];
    });
    shouldThrowExceptionWhenUsed([&] {
        [configuration _setIndexedDBDatabaseDirectory:fileURL];
    });
    shouldThrowExceptionWhenUsed([&] {
        [configuration _setWebSQLDatabaseDirectory:fileURL];
    });
    shouldThrowExceptionWhenUsed([&] {
        [configuration _setCookieStorageFile:fileURL];
    });
    shouldThrowExceptionWhenUsed([&] {
        [configuration _setResourceLoadStatisticsDirectory:fileURL];
    });
    shouldThrowExceptionWhenUsed([&] {
        [configuration _setCacheStorageDirectory:fileURL];
    });
    shouldThrowExceptionWhenUsed([&] {
        [configuration _setServiceWorkerRegistrationDirectory:fileURL];
    });

    // These properties shouldn't throw exceptions when set on a non-persistent data store.
    [configuration setDeviceManagementRestrictionsEnabled:YES];
    [configuration setHTTPProxy:[NSURL URLWithString:@"http://www.apple.com/"]];
    [configuration setHTTPSProxy:[NSURL URLWithString:@"https://www.apple.com/"]];
    [configuration setSourceApplicationBundleIdentifier:@"com.apple.Safari"];
    [configuration setSourceApplicationSecondaryIdentifier:@"com.apple.Safari"];
}

TEST(WKWebsiteDataStore, FetchPersistentWebStorage)
{
    auto dataTypes = [NSSet setWithObjects:WKWebsiteDataTypeLocalStorage, WKWebsiteDataTypeSessionStorage, nil];
    auto localStorageType = [NSSet setWithObjects:WKWebsiteDataTypeLocalStorage, nil];

    readyToContinue = false;
    [[WKWebsiteDataStore defaultDataStore] removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:^{
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);

    @autoreleasepool {
        RetainPtr webView = adoptNS([[WKWebView alloc] init]);
        RetainPtr navigationDelegate = adoptNS([[NavigationTestDelegate alloc] init]);
        [webView setNavigationDelegate:navigationDelegate.get()];
        [webView loadHTMLString:@"<script>sessionStorage.setItem('session', 'storage'); localStorage.setItem('local', 'storage');</script>" baseURL:[NSURL URLWithString:@"http://localhost"]];
        [navigationDelegate waitForDidFinishNavigation];
    }

    readyToContinue = false;
    [[WKWebsiteDataStore defaultDataStore] fetchDataRecordsOfTypes:dataTypes completionHandler:^(NSArray<WKWebsiteDataRecord *> * records) {
        EXPECT_EQ([records count], 1u);
        EXPECT_TRUE([[[records firstObject] dataTypes] isEqualToSet:localStorageType]);
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);
}

TEST(WKWebsiteDataStore, FetchNonPersistentWebStorage)
{
    auto nonPersistentDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:nonPersistentDataStore];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([[NavigationTestDelegate alloc] init]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadHTMLString:@"<script>sessionStorage.setItem('session', 'storage');localStorage.setItem('local', 'storage');</script>" baseURL:[NSURL URLWithString:@"http://localhost"]];
    [navigationDelegate waitForDidFinishNavigation];

    readyToContinue = false;
    [webView evaluateJavaScript:@"window.sessionStorage.getItem('session')" completionHandler:^(id result, NSError *) {
        EXPECT_TRUE([@"storage" isEqualToString:result]);
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);

    readyToContinue = false;
    [webView evaluateJavaScript:@"window.localStorage.getItem('local')" completionHandler:^(id result, NSError *) {
        EXPECT_TRUE([@"storage" isEqualToString:result]);
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);

    readyToContinue = false;
    [nonPersistentDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeSessionStorage] completionHandler:^(NSArray<WKWebsiteDataRecord *> *dataRecords) {
        EXPECT_EQ((int)dataRecords.count, 1);
        EXPECT_TRUE([[[dataRecords objectAtIndex:0] displayName] isEqualToString:@"localhost"]);
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);

    readyToContinue = false;
    [nonPersistentDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeLocalStorage] completionHandler:^(NSArray<WKWebsiteDataRecord *> *dataRecords) {
        EXPECT_EQ((int)dataRecords.count, 1);
        EXPECT_TRUE([[[dataRecords objectAtIndex:0] displayName] isEqualToString:@"localhost"]);
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);
}

TEST(WKWebsiteDataStore, SessionSetCount)
{
    auto countSessionSets = [] {
        __block bool done = false;
        __block uint64_t result = 0;
        [[WKWebsiteDataStore defaultDataStore] _countNonDefaultSessionSets:^(uint64_t count) {
            result = count;
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
        return result;
    };
    @autoreleasepool {
        RetainPtr webView0 = adoptNS([WKWebView new]);
        EXPECT_EQ(countSessionSets(), 0u);
        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        EXPECT_NULL(configuration.get()._attributedBundleIdentifier);
        configuration.get()._attributedBundleIdentifier = @"test.bundle.id.1";
        RetainPtr webView1 = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration.get()]);
        [webView1 loadHTMLString:@"hi" baseURL:nil];
        EXPECT_EQ(countSessionSets(), 1u);
        RetainPtr webView2 = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration.get()]);
        [webView2 loadHTMLString:@"hi" baseURL:nil];
        EXPECT_EQ(countSessionSets(), 1u);
        configuration.get()._attributedBundleIdentifier = @"test.bundle.id.2";
        RetainPtr webView3 = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration.get()]);
        [webView3 loadHTMLString:@"hi" baseURL:nil];
        EXPECT_EQ(countSessionSets(), 2u);
    }
    while (countSessionSets()) { }
}

TEST(WKWebsiteDataStore, ReferenceCycle)
{
    WeakObjCPtr<WKWebsiteDataStore> dataStore;
    WeakObjCPtr<WKHTTPCookieStore> cookieStore;
    @autoreleasepool {
        dataStore = [WKWebsiteDataStore nonPersistentDataStore];
        cookieStore = [dataStore httpCookieStore];
    }
    while (dataStore.get() || cookieStore.get())
        TestWebKitAPI::Util::spinRunLoop();
}

TEST(WKWebsiteDataStore, ClearCustomDataStoreNoWebViews)
{
    HTTPServer server([connectionCount = 0] (Connection connection) mutable {
        ++connectionCount;
        connection.receiveHTTPRequest([connection, connectionCount] (Vector<char>&& request) {
            switch (connectionCount) {
            case 1:
                connection.send(
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 5\r\n"
                    "Set-Cookie: a=b\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "Hello"_s);
                break;
            case 2:
                EXPECT_FALSE(contains(request.span(), "Cookie: a=b\r\n"_span));
                connection.send(
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 5\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "Hello"_s);
                break;
            default:
                ASSERT_NOT_REACHED();
            }
        });
    });


    NSURL *fileURL = [NSURL fileURLWithPath:@"/tmp/testcookiefile.cookie"];
    RetainPtr configuration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]);
    [configuration _setCookieStorageFile:fileURL];

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:configuration.get()]);
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100) configuration:viewConfiguration.get() addToWindow:YES]);

    auto *url = [NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/index.html", server.port()]];

    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    [webView _close];
    webView = nil;

    // Now that the WebView is closed, remove all website data.
    // Then recreate a WebView with the same configuration to confirm the website data was removed.
    static bool done;
    [dataStore removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:^{
        done = true;
    }];
    Util::run(&done);
    done = false;

    webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100) configuration:viewConfiguration.get() addToWindow:YES]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
}

TEST(WKWebsiteDataStore, DoNotCreateDefaultDataStore)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration.get() copy];
    EXPECT_FALSE([WKWebsiteDataStore _defaultDataStoreExists]);
}

TEST(WKWebsiteDataStore, DefaultHSTSStorageDirectory)
{
    RetainPtr configuration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]);
    EXPECT_NOT_NULL(configuration.get().hstsStorageDirectory);
}

static RetainPtr<WKWebsiteDataStore> createWebsiteDataStoreAndPrepare(NSUUID *uuid, NSString *pushPartition)
{
    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid]);
    websiteDataStoreConfiguration.get().webPushPartitionString = pushPartition;
    RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
    EXPECT_TRUE([websiteDataStoreConfiguration.get().identifier isEqual:uuid]);
    EXPECT_TRUE([websiteDataStore.get()._identifier isEqual:uuid]);
    EXPECT_TRUE([websiteDataStoreConfiguration.get().webPushPartitionString isEqual:pushPartition]);
    EXPECT_TRUE([websiteDataStore.get()._webPushPartition isEqual:pushPartition]);

    pid_t webprocessIdentifier;
    @autoreleasepool {
        RetainPtr handler = adoptNS([[TestMessageHandler alloc] init]);
        [handler addMessage:@"continue" withHandler:^{
            receivedScriptMessage = true;
        }];
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        NSString *htmlString = @"<script> \
            indexedDB.open('testDB').onsuccess = function(event) { \
                window.webkit.messageHandlers.testHandler.postMessage('continue'); \
            } \
        </script>";
        receivedScriptMessage = false;
        [webView loadHTMLString:htmlString baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        webprocessIdentifier = [webView _webProcessIdentifier];
        EXPECT_NE(webprocessIdentifier, 0);
    }

    // Running web process may hold WebsiteDataStore alive, so make ensure it exits before return.
    while (!kill(webprocessIdentifier, 0))
        TestWebKitAPI::Util::spinRunLoop();

    return websiteDataStore;
}

TEST(WKWebsiteDataStore, DataStoreWithIdentifierAndPushPartition)
{
    __block auto uuid = [NSUUID UUID];
    @autoreleasepool {
        // Make sure WKWebsiteDataStore with identifier does not exist so it can be deleted.
        createWebsiteDataStoreAndPrepare(uuid, @"partition");
    }
}

TEST(WKWebsiteDataStore, RemoveDataStoreWithIdentifier)
{
    NSString *uuidString = @"68753a44-4d6f-1226-9c60-0050e4c00067";
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:uuidString]);
    RetainPtr<NSURL> generalStorageDirectory;
    @autoreleasepool {
        // Make sure WKWebsiteDataStore with identifier does not exist.
        auto websiteDataStore = createWebsiteDataStoreAndPrepare(uuid.get(), @"");
        generalStorageDirectory = websiteDataStore.get()._configuration.generalStorageDirectory;
    }

    EXPECT_NOT_NULL(generalStorageDirectory.get());
    NSFileManager *fileManager = [NSFileManager defaultManager];
    EXPECT_TRUE([fileManager fileExistsAtPath:generalStorageDirectory.get().path]);

    __block bool done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
        EXPECT_NULL(error);
    }];
    TestWebKitAPI::Util::run(&done);
    EXPECT_FALSE([fileManager fileExistsAtPath:generalStorageDirectory.get().path]);
}

TEST(WKWebsiteDataStore, RemoveSessionWithIdentifierFromNetworkProcess)
{
    // Launch network process with operation on default data store.
    __block bool done = false;
    RetainPtr defaultDataStore = [WKWebsiteDataStore defaultDataStore];
    [defaultDataStore removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:^() {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    pid_t defaultNetworkProcessIdentifier = [defaultDataStore _networkProcessIdentifier];
    EXPECT_NE(defaultNetworkProcessIdentifier, 0);

    NSString *uuidString = @"68753a44-4d6f-1226-9c60-0050e4c00067";
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:uuidString]);
    RetainPtr<NSURL> generalStorageDirectory;
    @autoreleasepool {
        RetainPtr websiteDataStore = createWebsiteDataStoreAndPrepare(uuid.get(), @"");
        generalStorageDirectory = websiteDataStore.get()._configuration.generalStorageDirectory;
        EXPECT_EQ(defaultNetworkProcessIdentifier, [websiteDataStore _networkProcessIdentifier]);
    }

    EXPECT_NOT_NULL(generalStorageDirectory.get());
    NSFileManager *fileManager = [NSFileManager defaultManager];
    EXPECT_TRUE([fileManager fileExistsAtPath:generalStorageDirectory.get().path]);

    // Make sure network process is still alive.
    EXPECT_FALSE(kill(defaultNetworkProcessIdentifier, 0));

    done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
        EXPECT_NULL(error);
    }];
    TestWebKitAPI::Util::run(&done);
    EXPECT_FALSE([fileManager fileExistsAtPath:generalStorageDirectory.get().path]);
}

TEST(WKWebsiteDataStore, RemoveDataStoreWithIdentifierRemoveCredentials)
{
    // FIXME: we should use persistent credential for test after rdar://100722784 is in build.
    usePersistentCredentialStorage = false;
    done = false;
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00067"]);
    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    pid_t networkProcessIdentifier;
    @autoreleasepool {
        RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
        [websiteDataStore removeDataOfTypes:[WKWebsiteDataStore _allWebsiteDataTypesIncludingPrivate] modifiedSince:[NSDate distantPast] completionHandler:^{
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
        done = false;

        HTTPServer server(HTTPServer::respondWithChallengeThenOK);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr navigationDelegate = adoptNS([[NavigationTestDelegate alloc] init]);
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        [webView setNavigationDelegate:navigationDelegate.get()];
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d/", server.port()]]]];
        [navigationDelegate waitForDidFinishNavigation];

        [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeCredentials] completionHandler:^(NSArray<WKWebsiteDataRecord *> *dataRecords) {
            EXPECT_EQ((int)dataRecords.count, 1);
            for (WKWebsiteDataRecord *record in dataRecords)
                EXPECT_WK_STREQ([record displayName], @"127.0.0.1");
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
        done = false;
        networkProcessIdentifier = [websiteDataStore.get() _networkProcessIdentifier];
        EXPECT_NE(networkProcessIdentifier, 0);
    }

    // Wait until network process exits so we are sure website data files are not in use during removal.
    while (!kill(networkProcessIdentifier, 0))
        TestWebKitAPI::Util::spinRunLoop();

    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
        EXPECT_NULL(error);
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
    [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeCredentials] completionHandler:^(NSArray<WKWebsiteDataRecord *> *dataRecords) {
        int credentialCount = dataRecords.count;
        EXPECT_EQ(credentialCount, 0);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(WKWebsiteDataStore, RemoveDataStoreWithIdentifierErrorWhenInUse)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00067"]);
    auto websiteDataStore = createWebsiteDataStoreAndPrepare(uuid.get(), @"");
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setWebsiteDataStore:websiteDataStore.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView loadHTMLString:@"" baseURL:[NSURL URLWithString:@"https://webkit.org/"]];

    __block bool done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
        EXPECT_TRUE(!!error);
        EXPECT_TRUE([[error description] containsString:@"in use"]);
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(WKWebsiteDataStore, ListIdentifiers)
{
    __block auto uuid = [NSUUID UUID];
    @autoreleasepool {
        // Make sure WKWebsiteDataStore with identifier does not exist so it can be deleted.
        createWebsiteDataStoreAndPrepare(uuid, @"");
    }

    __block bool done = false;
    [WKWebsiteDataStore _fetchAllIdentifiers:^(NSArray<NSUUID *> * identifiers) {
        done = true;
        EXPECT_TRUE([identifiers containsObject:uuid]);
    }];
    TestWebKitAPI::Util::run(&done);

    // Clean up to not leave data on disk.
    done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid completionHandler:^(NSError *error) {
        done = true;
        EXPECT_NULL(error);
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(WKWebsiteDataStorePrivate, FetchWithSize)
{
    readyToContinue = false;
    [[WKWebsiteDataStore defaultDataStore] removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:^{
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);

    RetainPtr handler = adoptNS([[TestMessageHandler alloc] init]);
    [handler addMessage:@"continue" withHandler:^{
        receivedScriptMessage = true;
    }];
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    NSString *htmlString = @"<script> \
        localStorage.setItem('key', 'value'); \
        indexedDB.open('testDB').onsuccess = function(event) { \
            window.webkit.messageHandlers.testHandler.postMessage('continue'); \
        } \
    </script>";
    receivedScriptMessage = false;
    [webView loadHTMLString:htmlString baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);

    readyToContinue = false;
    [[WKWebsiteDataStore defaultDataStore] _fetchDataRecordsOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] withOptions:_WKWebsiteDataStoreFetchOptionComputeSizes completionHandler:^(NSArray<WKWebsiteDataRecord *> * records) {
        EXPECT_EQ([records count], 1u);
        WKWebsiteDataRecord *record = [records firstObject];
        EXPECT_TRUE([[record displayName] isEqualToString:@"webkit.org"]);
        _WKWebsiteDataSize *dataSize = [record _dataSize];
        EXPECT_GT([dataSize totalSize], 0u);
        NSSet *localStorageType = [NSSet setWithObjects:WKWebsiteDataTypeLocalStorage, nil];
        EXPECT_GT([dataSize sizeOfDataTypes:localStorageType], 0u);
        NSSet *indexedDBType = [NSSet setWithObjects:WKWebsiteDataTypeIndexedDBDatabases, nil];
        EXPECT_GT([dataSize sizeOfDataTypes:indexedDBType], 0u);
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);
}

TEST(WKWebsiteDataStore, DataStoreForNilIdentifier)
{
    bool hasException = false;
    @try {
        auto websiteDataStore = [WKWebsiteDataStore dataStoreForIdentifier:[[NSUUID alloc] initWithUUIDString:@"1234"]];
        EXPECT_NOT_NULL(websiteDataStore);
    } @catch (NSException *exception) {
        EXPECT_WK_STREQ(NSInvalidArgumentException, exception.name);
        EXPECT_WK_STREQ(@"Identifier is nil", exception.reason);
        hasException = true;
    }
    EXPECT_TRUE(hasException);
}

TEST(WKWebsiteDataStore, DataStoreForEmptyIdentifier)
{
    bool hasException = false;
    @try {
        auto data = [NSMutableData dataWithLength:16];
        unsigned char* dataBytes = (unsigned char*) [data mutableBytes];
        auto emptyUUID = [[NSUUID alloc] initWithUUIDBytes:dataBytes];
        auto websiteDataStore = [WKWebsiteDataStore dataStoreForIdentifier:emptyUUID];
        EXPECT_NOT_NULL(websiteDataStore);
    } @catch (NSException *exception) {
        EXPECT_WK_STREQ(NSInvalidArgumentException, exception.name);
        EXPECT_WK_STREQ(@"Identifier (00000000-0000-0000-0000-000000000000) is invalid for data store", exception.reason);
        hasException = true;
    }
    EXPECT_TRUE(hasException);
}

TEST(WKWebsiteDataStoreConfiguration, OriginQuotaRatio)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00067"]);
    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration.get() setVolumeCapacityOverride:[NSNumber numberWithInteger:2 * MB]];
    auto ratioNumber = [NSNumber numberWithDouble:0.5];
    [websiteDataStoreConfiguration.get() setOriginQuotaRatio:ratioNumber];
    EXPECT_TRUE([[websiteDataStoreConfiguration.get() originQuotaRatio] isEqualToNumber:ratioNumber]);
    RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
    RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
    [configuration setWebsiteDataStore:websiteDataStore.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    NSString *htmlString = @"<script> \
        var messageSent = false; \
        function sendMessage(message) { \
            if (messageSent) return; \
            messageSent = true; \
            window.webkit.messageHandlers.testHandler.postMessage(message); \
        }; \
        indexedDB.deleteDatabase('testRatio'); \
        var request = indexedDB.open('testRatio'); \
        request.onupgradeneeded = function(event) { \
            db = event.target.result; \
            os = db.createObjectStore('os'); \
            const item = new Array(1024 * 1024).join('x'); \
            os.put(item, 'key').onerror = function(event) { sendMessage(event.target.error.name); }; \
        }; \
        request.onsuccess = function() { sendMessage('Unexpected success'); }; \
        request.onerror = function(event) { sendMessage(event.target.error.name); }; \
    </script>";
    receivedScriptMessage = false;
    [webView loadHTMLString:htmlString baseURL:[NSURL URLWithString:@"http://webkit.org/"]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ(@"QuotaExceededError", [lastScriptMessage body]);
}

TEST(WKWebsiteDataStoreConfiguration, OriginQuotaRatioInvalidValue)
{
    bool hasException = false;
    @try {
        RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]);
        [websiteDataStoreConfiguration.get() setOriginQuotaRatio:[NSNumber numberWithDouble:-1.0]];
    } @catch (NSException *exception) {
        EXPECT_WK_STREQ(NSInvalidArgumentException, exception.name);
        EXPECT_WK_STREQ(@"OriginQuotaRatio must be in the range [0.0, 1]", exception.reason);
        hasException = true;
    }
    EXPECT_TRUE(hasException);
}

TEST(WKWebsiteDataStoreConfiguration, TotalQuotaRatio)
{
    done = false;
    receivedScriptMessage = false;
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00067"]);
    // Clear existing data.
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
        EXPECT_NULL(error);
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    NSString *htmlString = @"<script> \
        window.caches.open('test').then((cache) => { \
            return cache.put('https://webkit.org/test', new Response(new ArrayBuffer(20000))); \
        }).then(() => { \
            window.webkit.messageHandlers.testHandler.postMessage('success'); \
        }).catch(() => { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }); \
    </script>";
    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration.get() setTotalQuotaRatio:[NSNumber numberWithDouble:0.5]];
    [websiteDataStoreConfiguration.get() setVolumeCapacityOverride:[NSNumber numberWithInteger:100000]];
    RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
    RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
    [websiteDataStore _setResourceLoadStatisticsEnabled:NO];
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
    [configuration setWebsiteDataStore:websiteDataStore.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView loadHTMLString:htmlString baseURL:[NSURL URLWithString:@"https://first.com"]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    receivedScriptMessage = false;
    EXPECT_WK_STREQ(@"success", [lastScriptMessage body]);

    [webView loadHTMLString:htmlString baseURL:[NSURL URLWithString:@"https://second.com"]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    receivedScriptMessage = false;
    EXPECT_WK_STREQ(@"success", [lastScriptMessage body]);

    auto sortFunction = ^(WKWebsiteDataRecord *record1, WKWebsiteDataRecord *record2) {
        return [record1.displayName compare:record2.displayName];
    };
    [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeFetchCache] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
        EXPECT_EQ(records.count, 2u);
        auto sortedRecords = [records sortedArrayUsingComparator:sortFunction];
        EXPECT_WK_STREQ(@"first.com", [[sortedRecords objectAtIndex:0] displayName]);
        EXPECT_WK_STREQ(@"second.com", [[sortedRecords objectAtIndex:1] displayName]);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    // Close network process to ditch its cache for access times, otherwise access time will not be updated until 30 seconds have passed.
    kill([websiteDataStore _networkProcessIdentifier], SIGKILL);

    // Ensure new access time of first.com is later than second.com.
    Util::runFor(1_s);
    // Update recently used origin list.
    [webView loadHTMLString:htmlString baseURL:[NSURL URLWithString:@"https://first.com"]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    receivedScriptMessage = false;
    EXPECT_WK_STREQ(@"success", [lastScriptMessage body]);

    // Trigger eviction on second.com.
    [webView loadHTMLString:htmlString baseURL:[NSURL URLWithString:@"https://third.com"]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    receivedScriptMessage = false;
    EXPECT_WK_STREQ(@"success", [lastScriptMessage body]);

    [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeFetchCache] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
        EXPECT_EQ(records.count, 2u);
        auto sortedRecords = [records sortedArrayUsingComparator:sortFunction];
        EXPECT_WK_STREQ(@"first.com", [[sortedRecords objectAtIndex:0] displayName]);
        EXPECT_WK_STREQ(@"third.com", [[sortedRecords objectAtIndex:1] displayName]);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
}

TEST(WKWebsiteDataStoreConfiguration, TotalQuotaRatioWithResourceLoadStatisticsEnabled)
{
    done = false;
    receivedScriptMessage = false;
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00067"]);
    // Clear existing data.
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
        EXPECT_NULL(error);
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    NSString *htmlString = @"<script> \
        window.caches.open('test').then((cache) => { \
            return cache.put('https://webkit.org/test', new Response(new ArrayBuffer(20000))); \
        }).then(() => { \
            window.webkit.messageHandlers.testHandler.postMessage('success'); \
        }).catch(() => { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }); \
    </script>";
    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration.get() setTotalQuotaRatio:[NSNumber numberWithDouble:0.5]];
    [websiteDataStoreConfiguration.get() setVolumeCapacityOverride:[NSNumber numberWithDouble:100000]];
    RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
    RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
    [websiteDataStore _setResourceLoadStatisticsEnabled:YES];
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
    [configuration setWebsiteDataStore:websiteDataStore.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView loadHTMLString:htmlString baseURL:[NSURL URLWithString:@"https://first.com"]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    receivedScriptMessage = false;
    EXPECT_WK_STREQ(@"success", [lastScriptMessage body]);

    [webView loadHTMLString:htmlString baseURL:[NSURL URLWithString:@"https://second.com"]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    receivedScriptMessage = false;
    EXPECT_WK_STREQ(@"success", [lastScriptMessage body]);

    // Simulate user interaction on first.com and third.com.
    done = false;
    [websiteDataStore _logUserInteraction:[NSURL URLWithString:@"https://first.com"] completionHandler:^{
        done = true;
    }];
    Util::run(&done);
    
    done = false;
    [websiteDataStore _logUserInteraction:[NSURL URLWithString:@"https://third.com"] completionHandler:^{
        done = true;
    }];
    Util::run(&done);

    [webView loadHTMLString:htmlString baseURL:[NSURL URLWithString:@"https://third.com"]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    receivedScriptMessage = false;
    EXPECT_WK_STREQ(@"success", [lastScriptMessage body]);

    auto sortFunction = ^(WKWebsiteDataRecord *record1, WKWebsiteDataRecord *record2) {
        return [record1.displayName compare:record2.displayName];
    };
    [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeFetchCache] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
        EXPECT_EQ(records.count, 2u);
        auto sortedRecords = [records sortedArrayUsingComparator:sortFunction];
        EXPECT_WK_STREQ(@"first.com", [[sortedRecords objectAtIndex:0] displayName]);
        EXPECT_WK_STREQ(@"third.com", [[sortedRecords objectAtIndex:1] displayName]);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;
}

static NSString *htmlStringForTotalQuotaRatioTest(uint64_t size, bool shouldPersist)
{
    return [NSString stringWithFormat:@"<script> \
        window.caches.open('test').then((cache) => { \
            return cache.put('https://webkit.org/test', new Response(new ArrayBuffer(%llu))); \
        }).then(() => { \
            return %s; \
        }).then((result) => { \
            window.webkit.messageHandlers.testHandler.postMessage(result.toString()); \
        }).catch(() => { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }); \
    </script>", size, shouldPersist ? "navigator.storage.persist()" : "new String('success')"];
}

TEST(WKWebsiteDataStoreTotalQuota, EvictionSkipsPersistedDomain)
{
    done = false;
    receivedScriptMessage = false;
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00067"]);
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
        EXPECT_NULL(error);
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    RetainPtr<NSURL> generalStorageDirectory = websiteDataStoreConfiguration.get().generalStorageDirectory;
    // Set total quota to be 50000 bytes.
    [websiteDataStoreConfiguration setTotalQuotaRatio:[NSNumber numberWithDouble:0.5]];
    [websiteDataStoreConfiguration setVolumeCapacityOverride:[NSNumber numberWithDouble:100000]];
    [websiteDataStoreConfiguration setOriginQuotaRatio:[NSNumber numberWithDouble:0.5]];
    // Mark first.com eligible for persistent storage.
    [websiteDataStoreConfiguration setStandaloneApplicationURL:[NSURL URLWithString:@"https://first.com"]];

    RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
    RetainPtr websiteDataStoreDelegate = adoptNS([[WKWebsiteDataStoreTotalQuotaDelegate alloc] init]);
    websiteDataStore.get()._delegate = websiteDataStoreDelegate.get();
    RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
    // ITP must be enabled for setting persisted domain.
    [websiteDataStore _setResourceLoadStatisticsEnabled:YES];
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
    [configuration setWebsiteDataStore:websiteDataStore.get()];
    // Create separate views to make sure the visited origin is no longer active and will be eligible for eviction.
    @autoreleasepool {
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        receivedScriptMessage = false;
        [webView loadHTMLString:htmlStringForTotalQuotaRatioTest(20000, true) baseURL:[NSURL URLWithString:@"https://first.com"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        // first.com is allowed to be persisted.
        EXPECT_WK_STREQ(@"true", [lastScriptMessage body]);
    }

    @autoreleasepool {
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        receivedScriptMessage = false;
        [webView loadHTMLString:htmlStringForTotalQuotaRatioTest(20000, true) baseURL:[NSURL URLWithString:@"https://second.com"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        receivedScriptMessage = false;
        EXPECT_WK_STREQ(@"false", [lastScriptMessage body]);
    }

    @autoreleasepool {
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        receivedScriptMessage = false;
        [webView loadHTMLString:htmlStringForTotalQuotaRatioTest(40000, true) baseURL:[NSURL URLWithString:@"https://third.com"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"false", [lastScriptMessage body]);
    }

    [websiteDataStoreDelegate waitForDataEviction];
    NSArray<NSString *> *evictedDomains = [websiteDataStoreDelegate.get().lastEvictedDomains sortedArrayUsingSelector:@selector(compare:)];
    EXPECT_EQ(evictedDomains.count, 1u);
    NSString *domainsString = [evictedDomains componentsJoinedByString:@", "];
    EXPECT_WK_STREQ(@"second.com", domainsString);
}

TEST(WKWebsiteDataStoreTotalQuota, ClearPersistedDomain)
{
    done = false;
    receivedScriptMessage = false;
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00067"]);
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
        EXPECT_NULL(error);
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration setTotalQuotaRatio:[NSNumber numberWithDouble:0.5]];
    [websiteDataStoreConfiguration setVolumeCapacityOverride:[NSNumber numberWithDouble:100000]];
    [websiteDataStoreConfiguration setOriginQuotaRatio:[NSNumber numberWithDouble:0.5]];
    // Mark first.com eligible for persistent storage.
    [websiteDataStoreConfiguration setStandaloneApplicationURL:[NSURL URLWithString:@"https://first.com"]];
    RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
    RetainPtr websiteDataStoreDelegate = adoptNS([[WKWebsiteDataStoreTotalQuotaDelegate alloc] init]);
    websiteDataStore.get()._delegate = websiteDataStoreDelegate.get();
    RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
    [websiteDataStore _setResourceLoadStatisticsEnabled:YES];
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
    [configuration setWebsiteDataStore:websiteDataStore.get()];

    @autoreleasepool {
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        [webView loadHTMLString:htmlStringForTotalQuotaRatioTest(20000, true) baseURL:[NSURL URLWithString:@"https://first.com"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        receivedScriptMessage = false;
        // Persisted flag is set for first.com.
        EXPECT_WK_STREQ(@"true", [lastScriptMessage body]);
    }

    // Persisted flag of first.com should be cleared when its data is deleted.
    [websiteDataStore removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:^() {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    done = false;

    @autoreleasepool {
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        [webView loadHTMLString:htmlStringForTotalQuotaRatioTest(20000, false) baseURL:[NSURL URLWithString:@"https://first.com"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        receivedScriptMessage = false;
        EXPECT_WK_STREQ(@"success", [lastScriptMessage body]);
    }

    @autoreleasepool {
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        [webView loadHTMLString:htmlStringForTotalQuotaRatioTest(45000, false) baseURL:[NSURL URLWithString:@"https://third.com"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        receivedScriptMessage = false;
        EXPECT_WK_STREQ(@"success", [lastScriptMessage body]);
    }

    [websiteDataStoreDelegate waitForDataEviction];
    NSArray<NSString *> *evictedDomains = [websiteDataStoreDelegate.get().lastEvictedDomains sortedArrayUsingSelector:@selector(compare:)];
    EXPECT_EQ(evictedDomains.count, 1u);
    NSString *domainsString = [evictedDomains componentsJoinedByString:@", "];
    EXPECT_WK_STREQ(@"first.com", domainsString);
}

TEST(WKWebsiteDataStoreConfiguration, TotalQuotaRatioInvalidValue)
{
    bool hasException = false;
    @try {
        RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]);
        [websiteDataStoreConfiguration.get() setTotalQuotaRatio:[NSNumber numberWithDouble:2.0]];
    } @catch (NSException *exception) {
        EXPECT_WK_STREQ(NSInvalidArgumentException, exception.name);
        EXPECT_WK_STREQ(@"TotalQuotaRatio must be in the range [0.0, 1]", exception.reason);
        hasException = true;
    }
    EXPECT_TRUE(hasException);
}

TEST(WKWebsiteDataStoreConfiguration, QuotaRatioDefaultValue)
{
    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]);
    EXPECT_TRUE([websiteDataStoreConfiguration.get() originQuotaRatio]);
    EXPECT_EQ([[websiteDataStoreConfiguration.get() originQuotaRatio] doubleValue], 0.6);

    EXPECT_TRUE([websiteDataStoreConfiguration.get() totalQuotaRatio]);
    EXPECT_EQ([[websiteDataStoreConfiguration.get() totalQuotaRatio] doubleValue], 0.8);
}

TEST(WKWebsiteDataStoreConfiguration, PersistentNotificationLifetimeAndServiceWorkerRegistrationCountOverridesAreIndependent)
{
    RetainPtr configuration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    EXPECT_EQ([configuration overridePersistentNotificationMinimumLifetimeForTesting], 0u);
    EXPECT_EQ([configuration overrideServiceWorkerRegistrationCountTestingValue], 0u);

    [configuration setOverridePersistentNotificationMinimumLifetimeForTesting:5];
    EXPECT_EQ([configuration overridePersistentNotificationMinimumLifetimeForTesting], 5u);
    EXPECT_EQ([configuration overrideServiceWorkerRegistrationCountTestingValue], 0u);

    [configuration setOverrideServiceWorkerRegistrationCountTestingValue:3];
    EXPECT_EQ([configuration overridePersistentNotificationMinimumLifetimeForTesting], 5u);
    EXPECT_EQ([configuration overrideServiceWorkerRegistrationCountTestingValue], 3u);

    // The data store copies its configuration; both values must survive the copy.
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:configuration.get()]);
    RetainPtr<_WKWebsiteDataStoreConfiguration> copiedConfiguration = [dataStore _configuration];
    EXPECT_EQ([copiedConfiguration overridePersistentNotificationMinimumLifetimeForTesting], 5u);
    EXPECT_EQ([copiedConfiguration overrideServiceWorkerRegistrationCountTestingValue], 3u);
}

TEST(WKWebsiteDataStoreConfiguration, StandardVolumeCapacity)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00067"]);
    readyToContinue = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        readyToContinue = true;
    }];
    TestWebKitAPI::Util::run(&readyToContinue);

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    // Origin quota is 7 MB; standard reported origin quota is 1 MB.
    [websiteDataStoreConfiguration.get() setVolumeCapacityOverride:[NSNumber numberWithInteger:14 * MB]];
    [websiteDataStoreConfiguration.get() setStandardVolumeCapacity:[NSNumber numberWithInteger:2 * MB]];
    [websiteDataStoreConfiguration.get() setOriginQuotaRatio:[NSNumber numberWithDouble:0.5]];
    RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
    RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
    [configuration setWebsiteDataStore:websiteDataStore.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    NSString *htmlString = @"<script> \
        var db = null; \
        var number = 0; \
        function checkQuota() { \
            navigator.storage.estimate().then((estimate) => { \
                window.webkit.messageHandlers.testHandler.postMessage(estimate.quota.toString()); \
            }); \
        } \
        function storeMB(n) { \
        try { \
            const size = Math.ceil(n * 1024 * 1024); \
            const item = new Array(size).join('x'); \
            const os = db.transaction('os', 'readwrite').objectStore('os'); \
            var putRequest = os.put(item, ++number); \
            putRequest.onsuccess = checkQuota; \
            putRequest.onerror = function(event) { window.webkit.messageHandlers.testHandler.postMessage('Error'); }; \
        } catch(e) { \
            window.webkit.messageHandlers.testHandler.postMessage(e.toString()); \
        } \
        } \
        var request = indexedDB.open('testReportedQuota'); \
        request.onupgradeneeded = function(event) { \
            db = event.target.result; \
            db.createObjectStore('os'); \
        }; \
        request.onsuccess = function() { window.webkit.messageHandlers.testHandler.postMessage('Opened'); }; \
        request.onerror = function(event) { window.webkit.messageHandlers.testHandler.postMessage(event.target.error.name); }; \
    </script>";
    receivedScriptMessage = false;
    [webView loadHTMLString:htmlString baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ(@"Opened", [lastScriptMessage body]);

    // Usage is 0.
    receivedScriptMessage = false;
    [webView evaluateJavaScript:@"checkQuota()" completionHandler:nil];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ([[NSNumber numberWithInteger:1 * MB] stringValue], [lastScriptMessage body]);

    // Increase usage to a little over 0.8 MB - reported quota is doubled.
    receivedScriptMessage = false;
    [webView evaluateJavaScript:@"storeMB(0.8)" completionHandler:nil];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ([[NSNumber numberWithInteger:2 * MB] stringValue], [lastScriptMessage body]);

    // Increase usage to over 1.8 MB - reported quota is doubled.
    receivedScriptMessage = false;
    [webView evaluateJavaScript:@"storeMB(1)" completionHandler:nil];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ([[NSNumber numberWithInteger:4 * MB] stringValue], [lastScriptMessage body]);

    // Increase usage to over 2.8 MB - reported quota is actual quota.
    receivedScriptMessage = false;
    [webView evaluateJavaScript:@"storeMB(1)" completionHandler:nil];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ([[NSNumber numberWithInteger:7 * MB] stringValue], [lastScriptMessage body]);

    // Increase usage to over 3.8 MB - reported quota is actual quota.
    receivedScriptMessage = false;
    [webView evaluateJavaScript:@"storeMB(1)" completionHandler:nil];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ([[NSNumber numberWithInteger:7 * MB] stringValue], [lastScriptMessage body]);
}

TEST(WKWebsiteDataStorePrivate, CompletionHandlerForRemovalFromNetworkProcess)
{
    __block bool done = false;
    __block unsigned completionHandlerNumber = 0;

    // Create a web view that keeps default network process running.
    RetainPtr defaultConfiguration = adoptNS([WKWebViewConfiguration new]);
    RetainPtr defaultNavigationDelegate = adoptNS([[NavigationTestDelegate alloc] init]);
    RetainPtr defaultWebView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:defaultConfiguration.get()]);
    [defaultWebView setNavigationDelegate:defaultNavigationDelegate.get()];
    [defaultWebView loadHTMLString:@"" baseURL:[NSURL URLWithString:@"http://apple.com"]];
    [defaultNavigationDelegate waitForDidFinishNavigation];

    @autoreleasepool {
        // Create a new data store to be removed from network process.
        auto websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        [configuration setWebsiteDataStore:websiteDataStore];
        RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        RetainPtr navigationDelegate = adoptNS([[NavigationTestDelegate alloc] init]);
        [webView setNavigationDelegate:navigationDelegate.get()];
        [webView loadHTMLString:@"" baseURL:[NSURL URLWithString:@"http://webkit.org/"]];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_EQ(defaultConfiguration.get().websiteDataStore._networkProcessIdentifier, configuration.get().websiteDataStore._networkProcessIdentifier);

        done = false;
        [websiteDataStore _setCompletionHandlerForRemovalFromNetworkProcess:^(NSError *error) {
            EXPECT_NOT_NULL(error);
            EXPECT_TRUE([[error description] containsString:@"New completion handler is set"]);
            completionHandlerNumber = 1;
            done = true;
        }];

        [websiteDataStore _setCompletionHandlerForRemovalFromNetworkProcess:^(NSError *error) {
            EXPECT_NULL(error);
            completionHandlerNumber = 2;
            done = true;
        }];
        Util::run(&done);
        EXPECT_EQ(completionHandlerNumber, 1u);
        
        // Wait for WebsiteDataStore to be destroyed and removed from network process.
        done = false;
    }

    Util::run(&done);
    EXPECT_EQ(completionHandlerNumber, 2u);
}

TEST(WKWebsiteDataStorePrivate, ThirdPartyCookieBlockingModeUnchangedBetweenViews)
{
    RetainPtr<NSString> thirdPartyCookieBlockingMode;
    pid_t webProcessIdentifier = 0;
    @autoreleasepool {
        RetainPtr webView = adoptNS([[WKWebView alloc] init]);
        RetainPtr navigationDelegate = adoptNS([[NavigationTestDelegate alloc] init]);
        [webView setNavigationDelegate:navigationDelegate.get()];
        [webView loadHTMLString:@"" baseURL:[NSURL URLWithString:@"http://webkit.org"]];
        [navigationDelegate waitForDidFinishNavigation];
        thirdPartyCookieBlockingMode = [[WKWebsiteDataStore defaultDataStore] _thirdPartyCookieBlockingModeForTesting];
        webProcessIdentifier = [webView _webProcessIdentifier];
    }

    // Make sure WKWebView goes away.
    while (!kill(webProcessIdentifier, 0))
        TestWebKitAPI::Util::spinRunLoop();

    EXPECT_WK_STREQ([[WKWebsiteDataStore defaultDataStore] _thirdPartyCookieBlockingModeForTesting], thirdPartyCookieBlockingMode.get());
}

#if PLATFORM(MAC)

TEST(WKWebsiteDataStore, DoNotLogNetworkConnectionsInEphemeralSessions)
{
    HTTPServer server { { }, HTTPServer::Protocol::Http };
    server.addResponse("/index.html"_s, { "<html><body>Hello world</body></html>"_s });

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setWebsiteDataStore:WKWebsiteDataStore.nonPersistentDataStore];

    auto urlToLoad = [NSURL URLWithString:[NSString stringWithFormat:@"http://localhost:%u/index.html", server.port()]];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:urlToLoad]];

    EXPECT_EQ(server.totalConnections(), 1U);
    EXPECT_EQ([webView collectLogsForNewConnections].count, 0U);
}

#endif // PLATFORM(MAC)

TEST(StorageSiteValidation, LoadWebArchive)
{
    RetainPtr websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    [websiteDataStore _setStorageSiteValidationEnabled:YES];
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr messageHandler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:messageHandler.get() name:@"testHandler"];
    [configuration setWebsiteDataStore:websiteDataStore];
    RetainPtr<NSURL> webArchiveURL = [NSBundle.test_resourcesBundle URLForResource:@"example" withExtension:@"webarchive"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([[TestNavigationDelegate alloc] init]);
    __block bool webContentProcessTerminated = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *view, _WKProcessTerminationReason reason) {
        // Setting receivedScriptMessage to end wait if web process is terminated.
        receivedScriptMessage = true;
        webContentProcessTerminated = true;
    };
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:webArchiveURL.get()]];
    [navigationDelegate waitForDidFinishNavigation];

    receivedScriptMessage = false;
    NSString *javaScriptString = @"request = window.indexedDB.open('testDB'); \
        request.onsuccess = () => { window.webkit.messageHandlers.testHandler.postMessage('Success'); }; \
        request.onerror = () => { window.webkit.messageHandlers.testHandler.postMessage('Error'); };";
    [webView evaluateJavaScript:javaScriptString completionHandler:nil];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ(@"Success", [lastScriptMessage body]);
    EXPECT_FALSE(webContentProcessTerminated);
}

TEST(StorageSiteValidation, StorageBlockingPolicyAllowAll)
{
    HTTPServer server({
        { "/setitem"_s, { "<script>window.localStorage.setItem('key', 'value')</script>"_s } },
        { "/getitem"_s, { "<script>window.webkit.messageHandlers.testHandler.postMessage(localStorage.getItem('key'));</script>"_s } },
        { "/webkit"_s, { "<iframe src='https://example.com/getitem'></iframe>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [[configuration websiteDataStore] _setStorageSiteValidationEnabled:YES];
    // _WKStorageBlockingPolicyAllowAll allows 3rd-party to use unpartitioned storage for WebStorage.
    [[configuration preferences] _setStorageBlockingPolicy:_WKStorageBlockingPolicyAllowAll];
    RetainPtr messageHandler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:messageHandler.get() name:@"testHandler"];
    RetainPtr sharedDelegate = adoptNS([TestNavigationDelegate new]);
    [sharedDelegate allowAnyTLSCertificate];
    RetainPtr setWebView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [setWebView setNavigationDelegate:sharedDelegate.get()];
    RetainPtr getWebView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [getWebView setNavigationDelegate:sharedDelegate.get()];

    [setWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/setitem"]]];
    [sharedDelegate waitForDidFinishNavigation];

    // Ensure item is stored by getting it from a different view.
    receivedScriptMessage = false;
    [getWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/getitem"]]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ(@"value", [lastScriptMessage body]);

    RetainPtr validateDelegate = adoptNS([TestNavigationDelegate new]);
    [validateDelegate allowAnyTLSCertificate];
    __block bool webContentProcessTerminated = false;
    validateDelegate.get().webContentProcessDidTerminate = ^(WKWebView *view, _WKProcessTerminationReason reason) {
        // Setting receivedScriptMessage to end wait if web process is terminated.
        receivedScriptMessage = true;
        webContentProcessTerminated = true;
    };
    RetainPtr validateWebView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [validateWebView setNavigationDelegate:validateDelegate.get()];

    // Validate that 3rd-party frame can get the item.
    receivedScriptMessage = false;
    [validateWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    TestWebKitAPI::Util::run(&receivedScriptMessage);
    EXPECT_WK_STREQ(@"value", [lastScriptMessage body]);
    EXPECT_FALSE(webContentProcessTerminated);
}

TEST(TimeBasedEviction, Basic)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00068"]);
    done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration setTimeBasedEvictionMode:_WKTimeBasedEvictionModeAllTypes];
    [websiteDataStoreConfiguration setTimeBasedEvictionThreshold:2.0];
    [websiteDataStoreConfiguration setTimeBasedEvictionIntervalOverride:@0];
    [websiteDataStoreConfiguration setDefaultTrackingPreventionEnabledOverride:@NO];

    NSString *idbHTML = @"<script> \
        var request = indexedDB.open('testDB'); \
        request.onupgradeneeded = function(event) { \
            event.target.result.createObjectStore('store'); \
        }; \
        request.onsuccess = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('done'); \
        }; \
        request.onerror = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }; \
    </script>";

    @autoreleasepool {
        RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
        RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

        receivedScriptMessage = false;
        [webView loadHTMLString:idbHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        // Wait so example1.com data becomes stale.
        TestWebKitAPI::Util::runFor(2_s);

        // Load example2.com — its data will be fresh.
        receivedScriptMessage = false;
        [webView loadHTMLString:idbHTML baseURL:[NSURL URLWithString:@"https://example2.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        done = false;
        [websiteDataStore fetchDataRecordsOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
            EXPECT_EQ(2u, records.count);
            NSArray *sortedRecords = [records sortedArrayUsingComparator:^(WKWebsiteDataRecord *a, WKWebsiteDataRecord *b) {
                return [a.displayName compare:b.displayName];
            }];
            EXPECT_WK_STREQ(@"example1.com", [sortedRecords[0] displayName]);
            EXPECT_WK_STREQ(@"example2.com", [sortedRecords[1] displayName]);
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }

    auto evictedDomains = triggerTimeBasedEviction(websiteDataStoreConfiguration.get());
    EXPECT_EQ(1u, evictedDomains.get().count);
    EXPECT_WK_STREQ(@"example1.com", evictedDomains.get()[0]);
}

TEST(TimeBasedEviction, IndexedDBReadUpdatesTimestamp)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00069"]);
    done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration setTimeBasedEvictionMode:_WKTimeBasedEvictionModeAllTypes];
    [websiteDataStoreConfiguration setTimeBasedEvictionThreshold:2.0];
    [websiteDataStoreConfiguration setTimeBasedEvictionIntervalOverride:@0];
    [websiteDataStoreConfiguration setDefaultTrackingPreventionEnabledOverride:@NO];
    [websiteDataStoreConfiguration setLastModificationTimeUpdateIntervalOverride:@0];

    NSString *idbWriteHTML = @"<script> \
        var request = indexedDB.open('testDB'); \
        request.onupgradeneeded = function(event) { \
            var store = event.target.result.createObjectStore('store'); \
            store.put('value', 'key'); \
        }; \
        request.onsuccess = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('done'); \
        }; \
        request.onerror = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }; \
    </script>";

    NSString *idbReadHTML = @"<script> \
        var request = indexedDB.open('testDB'); \
        request.onsuccess = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('done'); \
        }; \
        request.onerror = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }; \
    </script>";

    @autoreleasepool {
        RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
        RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

        // Write data for both origins.
        receivedScriptMessage = false;
        [webView loadHTMLString:idbWriteHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        receivedScriptMessage = false;
        [webView loadHTMLString:idbWriteHTML baseURL:[NSURL URLWithString:@"https://example2.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        // Wait so both origins' data becomes stale.
        TestWebKitAPI::Util::runFor(2_s);

        // Read from example1.com — this should update its modification timestamp.
        receivedScriptMessage = false;
        [webView loadHTMLString:idbReadHTML baseURL:[NSURL URLWithString:@"https://example1.com"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        done = false;
        [websiteDataStore fetchDataRecordsOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
            EXPECT_EQ(2u, records.count);
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }

    // example2.com should be evicted (stale), example1.com should remain (read refreshed its timestamp).
    auto evictedDomains = triggerTimeBasedEviction(websiteDataStoreConfiguration.get());
    EXPECT_EQ(1u, evictedDomains.get().count);
    EXPECT_WK_STREQ(@"example2.com", evictedDomains.get()[0]);
}

TEST(TimeBasedEviction, LocalStorageReadUpdatesTimestamp)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c0006a"]);
    done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration setTimeBasedEvictionMode:_WKTimeBasedEvictionModeAllTypes];
    [websiteDataStoreConfiguration setTimeBasedEvictionThreshold:2.0];
    [websiteDataStoreConfiguration setTimeBasedEvictionIntervalOverride:@0];
    [websiteDataStoreConfiguration setDefaultTrackingPreventionEnabledOverride:@NO];
    [websiteDataStoreConfiguration setLastModificationTimeUpdateIntervalOverride:@0];

    NSString *localStorageWriteHTML = @"<script> \
        localStorage.setItem('key', 'value'); \
        window.webkit.messageHandlers.testHandler.postMessage('done'); \
    </script>";

    NSString *localStorageReadHTML = @"<script> \
        var result = localStorage.getItem('key'); \
        window.webkit.messageHandlers.testHandler.postMessage(result); \
    </script>";

    @autoreleasepool {
        RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
        RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

        // Write data for both origins.
        receivedScriptMessage = false;
        [webView loadHTMLString:localStorageWriteHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        receivedScriptMessage = false;
        [webView loadHTMLString:localStorageWriteHTML baseURL:[NSURL URLWithString:@"https://example2.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        // Wait so both origins' data becomes stale.
        TestWebKitAPI::Util::runFor(2_s);

        // Read from example1.com — this should update its modification timestamp.
        receivedScriptMessage = false;
        [webView loadHTMLString:localStorageReadHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"value", [lastScriptMessage body]);

        done = false;
        [websiteDataStore fetchDataRecordsOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
            EXPECT_EQ(2u, records.count);
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }

    // example2.com should be evicted (stale), example1.com should remain (read refreshed its timestamp).
    auto evictedDomains = triggerTimeBasedEviction(websiteDataStoreConfiguration.get());
    EXPECT_EQ(1u, evictedDomains.get().count);
    EXPECT_WK_STREQ(@"example2.com", evictedDomains.get()[0]);
}

TEST(TimeBasedEviction, CacheStorageReadUpdatesTimestamp)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c0006b"]);
    done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration setTimeBasedEvictionMode:_WKTimeBasedEvictionModeAllTypes];
    [websiteDataStoreConfiguration setTimeBasedEvictionThreshold:2.0];
    [websiteDataStoreConfiguration setTimeBasedEvictionIntervalOverride:@0];
    [websiteDataStoreConfiguration setDefaultTrackingPreventionEnabledOverride:@NO];
    [websiteDataStoreConfiguration setLastModificationTimeUpdateIntervalOverride:@0];

    NSString *cacheWriteHTML = @"<script> \
        window.caches.open('test').then((cache) => { \
            return cache.put('https://webkit.org/test', new Response('hello')); \
        }).then(() => { \
            window.webkit.messageHandlers.testHandler.postMessage('done'); \
        }).catch(() => { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }); \
    </script>";

    NSString *cacheReadHTML = @"<script> \
        window.caches.open('test').then((cache) => { \
            return cache.match('https://webkit.org/test'); \
        }).then((response) => { \
            window.webkit.messageHandlers.testHandler.postMessage(response ? 'done' : 'miss'); \
        }).catch(() => { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }); \
    </script>";

    @autoreleasepool {
        RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
        RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

        // Write data for both origins.
        receivedScriptMessage = false;
        [webView loadHTMLString:cacheWriteHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        receivedScriptMessage = false;
        [webView loadHTMLString:cacheWriteHTML baseURL:[NSURL URLWithString:@"https://example2.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        // Wait so both origins' data becomes stale.
        TestWebKitAPI::Util::runFor(2_s);

        // Read from example1.com — this should update its modification timestamp.
        receivedScriptMessage = false;
        [webView loadHTMLString:cacheReadHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        done = false;
        [websiteDataStore fetchDataRecordsOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
            EXPECT_EQ(2u, records.count);
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }

    // example2.com should be evicted (stale), example1.com should remain (read refreshed its timestamp).
    auto evictedDomains = triggerTimeBasedEviction(websiteDataStoreConfiguration.get());
    EXPECT_EQ(1u, evictedDomains.get().count);
    EXPECT_WK_STREQ(@"example2.com", evictedDomains.get()[0]);
}

TEST(TimeBasedEviction, FileSystemAPIReadUpdatesTimestamp)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c0006c"]);
    done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration setTimeBasedEvictionMode:_WKTimeBasedEvictionModeAllTypes];
    [websiteDataStoreConfiguration setTimeBasedEvictionThreshold:2.0];
    [websiteDataStoreConfiguration setTimeBasedEvictionIntervalOverride:@0];
    [websiteDataStoreConfiguration setDefaultTrackingPreventionEnabledOverride:@NO];
    [websiteDataStoreConfiguration setLastModificationTimeUpdateIntervalOverride:@0];

    NSString *fsWriteHTML = @"<script> \
        async function write() { \
            try { \
                var root = await navigator.storage.getDirectory(); \
                await root.getFileHandle('test.txt', { 'create' : true }); \
                window.webkit.messageHandlers.testHandler.postMessage('done'); \
            } catch(err) { \
                window.webkit.messageHandlers.testHandler.postMessage('error: ' + err.message); \
            } \
        } \
        write(); \
    </script>";

    NSString *fsReadHTML = @"<script> \
        async function read() { \
            try { \
                var root = await navigator.storage.getDirectory(); \
                await root.getFileHandle('test.txt', { 'create' : false }); \
                window.webkit.messageHandlers.testHandler.postMessage('done'); \
            } catch(err) { \
                window.webkit.messageHandlers.testHandler.postMessage('error: ' + err.message); \
            } \
        } \
        read(); \
    </script>";

    @autoreleasepool {
        RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
        RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        auto preferences = [configuration preferences];
        preferences._fileSystemAccessEnabled = YES;
        preferences._storageAPIEnabled = YES;
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

        // Write data for both origins.
        receivedScriptMessage = false;
        [webView loadHTMLString:fsWriteHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        receivedScriptMessage = false;
        [webView loadHTMLString:fsWriteHTML baseURL:[NSURL URLWithString:@"https://example2.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        // Wait so both origins' data becomes stale.
        TestWebKitAPI::Util::runFor(2_s);

        // Read from example1.com — this should update its modification timestamp.
        receivedScriptMessage = false;
        [webView loadHTMLString:fsReadHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        done = false;
        [websiteDataStore fetchDataRecordsOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
            EXPECT_EQ(2u, records.count);
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }

    // example2.com should be evicted (stale), example1.com should remain (read refreshed its timestamp).
    auto evictedDomains = triggerTimeBasedEviction(websiteDataStoreConfiguration.get());
    EXPECT_EQ(1u, evictedDomains.get().count);
    EXPECT_WK_STREQ(@"example2.com", evictedDomains.get()[0]);
}

TEST(TimeBasedEviction, DiskCacheAccessUpdatesTimestamp)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c0006d"]);
    done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    HTTPServer server({
        { "/page"_s, { "<script>fetch('/resource').then(r=>r.text()).then(()=>window.webkit.messageHandlers.testHandler.postMessage('done')).catch(e=>window.webkit.messageHandlers.testHandler.postMessage('error:'+e))</script>"_s } },
        { "/resource"_s, { {{ "Cache-Control"_s, "max-age=3600"_s }}, "cached-data"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration setTimeBasedEvictionMode:_WKTimeBasedEvictionModeAllTypes];
    [websiteDataStoreConfiguration setTimeBasedEvictionThreshold:2.0];
    [websiteDataStoreConfiguration setTimeBasedEvictionIntervalOverride:@0];
    [websiteDataStoreConfiguration setDefaultTrackingPreventionEnabledOverride:@NO];
    [websiteDataStoreConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];

    NSString *idbHTML = @"<script> \
        var request = indexedDB.open('testDB'); \
        request.onupgradeneeded = function(event) { \
            event.target.result.createObjectStore('store'); \
        }; \
        request.onsuccess = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('done'); \
        }; \
        request.onerror = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }; \
    </script>";

    RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);

    @autoreleasepool {
        RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        RetainPtr navigationDelegate = adoptNS([[TestNavigationDelegate alloc] init]);
        [navigationDelegate allowAnyTLSCertificate];
        [webView setNavigationDelegate:navigationDelegate.get()];

        // Write IDB data for example1.com and example2.com
        receivedScriptMessage = false;
        [webView loadHTMLString:idbHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        receivedScriptMessage = false;
        [webView loadHTMLString:idbHTML baseURL:[NSURL URLWithString:@"https://example2.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        // Wait so both origins become stale.
        TestWebKitAPI::Util::runFor(2_s);

        // Update disk cache for example1.com.
        receivedScriptMessage = false;
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example1.com/page"]]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        // Wait for the disk cache write to flush (NetworkCacheStorage has a 1-second initial write delay).
        // FIXME: Add an SPI to configure the write delay or to get notification when the write finishes.
        TestWebKitAPI::Util::runFor(1.5_s);
    }

    // example2.com should be evicted (stale), example1.com should remain (disk cache access refreshed its timestamp).
    auto evictedDomains = triggerTimeBasedEviction(websiteDataStoreConfiguration.get());
    EXPECT_EQ(1u, evictedDomains.get().count);
    EXPECT_WK_STREQ(@"example2.com", evictedDomains.get()[0]);
}

TEST(TimeBasedEviction, ThrottledToConfiguredInterval)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c0006e"]);
    done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration setTimeBasedEvictionMode:_WKTimeBasedEvictionModeAllTypes];
    // Set a small eviction threshold so all origins are removed at eviction.
    [websiteDataStoreConfiguration setTimeBasedEvictionThreshold:0];
    // Set a small eviction interval so eviction happens at every session initialization.
    [websiteDataStoreConfiguration setTimeBasedEvictionIntervalOverride:@0];
    [websiteDataStoreConfiguration setDefaultTrackingPreventionEnabledOverride:@NO];

    NSString *idbHTML = @"<script> \
        var request = indexedDB.open('testDB'); \
        request.onupgradeneeded = function(event) { \
            event.target.result.createObjectStore('store'); \
        }; \
        request.onsuccess = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('done'); \
        }; \
        request.onerror = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }; \
    </script>";

    // First session: write data for example1.com.
    @autoreleasepool {
        RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
        RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

        receivedScriptMessage = false;
        [webView loadHTMLString:idbHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);
    }

    // Second session: eviction runs and example1.com is evicted.
    @autoreleasepool {
        RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
        RetainPtr evictionDelegate = adoptNS([[WKWebsiteDataStoreTotalQuotaDelegate alloc] init]);
        websiteDataStore.get()._delegate = evictionDelegate.get();

        // Trigger session initialization by loading a page.
        RetainPtr initConfig = adoptNS([[WKWebViewConfiguration alloc] init]);
        [initConfig setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr initWebView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:initConfig.get()]);
        [initWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];

        [evictionDelegate waitForDataEviction];
        NSArray<NSString *> *evictedDomains = [evictionDelegate.get().lastEvictedDomains sortedArrayUsingSelector:@selector(compare:)];
        EXPECT_EQ(1u, evictedDomains.count);
        EXPECT_WK_STREQ(@"example1.com", evictedDomains[0]);

        // Write new data for example2.com within this session.
        RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

        receivedScriptMessage = false;
        [webView loadHTMLString:idbHTML baseURL:[NSURL URLWithString:@"https://example2.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);
    }

    // Third session: eviction should NOT run because the eviction interval (3600s) hasn't elapsed.
    [websiteDataStoreConfiguration setTimeBasedEvictionIntervalOverride:@3600];
    RetainPtr websiteDataStore3 = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
    done = false;
    [websiteDataStore3 fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeIndexedDBDatabases] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
        EXPECT_EQ(1u, records.count);
        EXPECT_WK_STREQ(@"example2.com", [[records firstObject] displayName]);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

static constexpr auto swPageHTML = R"SWRESOURCE(
<script>
navigator.serviceWorker.register('/sw.js').then((registration) => {
    window.webkit.messageHandlers.testHandler.postMessage('registered');
}).catch((error) => {
    window.webkit.messageHandlers.testHandler.postMessage('error: ' + error);
});
</script>
)SWRESOURCE"_s;

static constexpr auto swScriptJS = R"SWRESOURCE(
self.addEventListener('install', (event) => {
    self.skipWaiting();
});
)SWRESOURCE"_s;

TEST(TimeBasedEviction, ServiceWorkerRegistrationsOnlyMode)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c0006f"]);
    done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration setTimeBasedEvictionMode:_WKTimeBasedEvictionModeServiceWorkerRegistrationsOnly];
    [websiteDataStoreConfiguration setTimeBasedEvictionThreshold:0];
    [websiteDataStoreConfiguration setTimeBasedEvictionIntervalOverride:@0];
    [websiteDataStoreConfiguration setDefaultTrackingPreventionEnabledOverride:@NO];

    NSString *idbHTML = @"<script> \
        var request = indexedDB.open('testDB'); \
        request.onupgradeneeded = function(event) { \
            event.target.result.createObjectStore('store'); \
        }; \
        request.onsuccess = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('done'); \
        }; \
        request.onerror = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }; \
    </script>";

    @autoreleasepool {
        TestWebKitAPI::HTTPServer server({
            { "/"_s, { swPageHTML } },
            { "/sw.js"_s, { { { "Content-Type"_s, "application/javascript"_s } }, swScriptJS } }
        });

        RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
        RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

        // Register a service worker.
        receivedScriptMessage = false;
        [webView loadRequest:server.request()];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"registered", [lastScriptMessage body]);

        // Also store IndexedDB data for the same origin.
        receivedScriptMessage = false;
        [webView loadHTMLString:idbHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        [webView _close];

        [websiteDataStore _storeServiceWorkerRegistrations:^{
            done = true;
        }];
        done = false;
        TestWebKitAPI::Util::run(&done);

        // Verify both data types exist.
        done = false;
        [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObjects:WKWebsiteDataTypeServiceWorkerRegistrations, WKWebsiteDataTypeIndexedDBDatabases, nil] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
            EXPECT_GE(records.count, 1u);
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }

    // Trigger eviction in ServiceWorkerRegistrationsOnly mode.
    auto evictedDomains = triggerTimeBasedEviction(websiteDataStoreConfiguration.get());
    EXPECT_GE(evictedDomains.get().count, 1u);

    @autoreleasepool {
        RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
        done = false;
        [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeIndexedDBDatabases] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
            EXPECT_EQ(1u, records.count);
            EXPECT_WK_STREQ(@"example1.com", [[records firstObject] displayName]);
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);

        // Verify SW registrations are gone.
        done = false;
        [websiteDataStore fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeServiceWorkerRegistrations] completionHandler:^(NSArray<WKWebsiteDataRecord *> *records) {
            EXPECT_EQ(0u, records.count);
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }
}

TEST(TimeBasedEviction, PushSubscriptionOriginNotEvicted)
{
    RetainPtr uuid = adoptNS([[NSUUID alloc] initWithUUIDString:@"68753a44-4d6f-1226-9c60-0050e4c00070"]);
    done = false;
    [WKWebsiteDataStore _removeDataStoreWithIdentifier:uuid.get() completionHandler:^(NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    RetainPtr websiteDataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:uuid.get()]);
    [websiteDataStoreConfiguration setTimeBasedEvictionMode:_WKTimeBasedEvictionModeAllTypes];
    [websiteDataStoreConfiguration setTimeBasedEvictionThreshold:0];
    [websiteDataStoreConfiguration setTimeBasedEvictionIntervalOverride:@0];
    [websiteDataStoreConfiguration setDefaultTrackingPreventionEnabledOverride:@NO];
    [websiteDataStoreConfiguration setMockPushSubscriptionOriginsForTesting:@[@"https://example1.com"]];

    NSString *idbHTML = @"<script> \
        var request = indexedDB.open('testDB'); \
        request.onupgradeneeded = function(event) { \
            event.target.result.createObjectStore('store'); \
        }; \
        request.onsuccess = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('done'); \
        }; \
        request.onerror = function() { \
            window.webkit.messageHandlers.testHandler.postMessage('error'); \
        }; \
    </script>";

    @autoreleasepool {
        RetainPtr websiteDataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:websiteDataStoreConfiguration.get()]);
        RetainPtr handler = adoptNS([[WKWebsiteDataStoreMessageHandler alloc] init]);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
        [configuration setWebsiteDataStore:websiteDataStore.get()];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

        // Write data for example1.com (the push-subscribed origin) and example2.com.
        receivedScriptMessage = false;
        [webView loadHTMLString:idbHTML baseURL:[NSURL URLWithString:@"https://example1.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);

        receivedScriptMessage = false;
        [webView loadHTMLString:idbHTML baseURL:[NSURL URLWithString:@"https://example2.com/"]];
        TestWebKitAPI::Util::run(&receivedScriptMessage);
        EXPECT_WK_STREQ(@"done", [lastScriptMessage body]);
    }

    // Eviction should remove example2.com but spare example1.com because it has
    // a push subscription according to the mock.
    auto evictedDomains = triggerTimeBasedEviction(websiteDataStoreConfiguration.get());
    EXPECT_EQ(1u, evictedDomains.get().count);
    EXPECT_WK_STREQ(@"example2.com", evictedDomains.get()[0]);
}

// IsolatedSiteStore::Signal.
constexpr NSUInteger firstPartyVisitSignal = 1 << 1;
constexpr NSUInteger firstPartyUserGestureSignal = 1 << 2;

static NSUInteger isolatedSiteSignals(WKWebsiteDataStore *dataStore, NSString *urlString)
{
    return [[dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:urlString]] unsignedIntegerValue];
}

static NSURL *temporaryDirectoryForIsolatedSiteStoreTest(NSString *name)
{
    NSURL *directory = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:name] isDirectory:YES];
    [[NSFileManager defaultManager] removeItemAtPath:directory.path error:nil];
    return directory;
}

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> webViewForIsolatedSiteStoreTest(const HTTPServer& server)
{
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    storeConfiguration.get().isolatedSiteStoreUserSignalsEnabled = YES;
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setHighValueFraudTargetDomainsForTesting:@[]];

    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:viewConfiguration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();
    return { WTF::move(webView), WTF::move(navigationDelegate) };
}

TEST(WKWebsiteDataStore, FirstPartyVisitMarksSiteAsIsolated)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "iframe content"_s } },
        { "/webkit"_s, { "webkit as a top-level page"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = webViewForIsolatedSiteStoreTest(server);
    WKWebsiteDataStore *dataStore = [webView configuration].websiteDataStore;

    EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://example.com/"]]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // The top-level site is marked; the site that only appeared as a subframe is not in the store at
    // all.
    EXPECT_TRUE(isolatedSiteSignals(dataStore, @"https://example.com/") & firstPartyVisitSignal);
    EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://webkit.org/"]]);

    // Visiting that same site as a top-level page does mark it.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_TRUE(isolatedSiteSignals(dataStore, @"https://webkit.org/") & firstPartyVisitSignal);
}

#if PLATFORM(MAC)

TEST(WKWebsiteDataStore, FirstPartyUserGestureMarksSiteAsIsolated)
{
    HTTPServer server({
        { "/example"_s, { "<body style='margin:0'><div id='target' style='width:300px;height:300px'></div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = webViewForIsolatedSiteStoreTest(server);
    WKWebsiteDataStore *dataStore = [webView configuration].websiteDataStore;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_TRUE(isolatedSiteSignals(dataStore, @"https://example.com/") & firstPartyVisitSignal);
    EXPECT_FALSE(isolatedSiteSignals(dataStore, @"https://example.com/") & firstPartyUserGestureSignal);

    // A script-synthesized click constructs no UserGestureIndicator, so it is not a gesture.
    [webView objectByEvaluatingJavaScript:@"document.getElementById('target').click(); true"];
    [webView objectByEvaluatingJavaScript:@"true"];
    EXPECT_FALSE(isolatedSiteSignals(dataStore, @"https://example.com/") & firstPartyUserGestureSignal);

    [webView sendClickAtPoint:NSMakePoint(100, 100)];
    [webView waitForPendingMouseEvents];

    EXPECT_TRUE(Util::waitFor([&] {
        return !!(isolatedSiteSignals(dataStore, @"https://example.com/") & firstPartyUserGestureSignal);
    }));
}

TEST(WKWebsiteDataStore, FirstPartyUserGestureInSubframeDoesNotMarkSubframeSite)
{
    HTTPServer server({
        { "/example"_s, { "<body style='margin:0'><iframe src='https://webkit.org/iframe' style='width:300px;height:300px;border:0'></iframe></body>"_s } },
        { "/iframe"_s, { "<body style='margin:0'><div style='width:300px;height:300px'></div></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = webViewForIsolatedSiteStoreTest(server);
    WKWebsiteDataStore *dataStore = [webView configuration].websiteDataStore;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // The gesture lands inside the cross-site iframe, but it is the site the user is using as a page
    // that gets the gesture signal.
    [webView sendClickAtPoint:NSMakePoint(100, 100)];
    [webView waitForPendingMouseEvents];

    EXPECT_TRUE(Util::waitFor([&] {
        return !!(isolatedSiteSignals(dataStore, @"https://example.com/") & firstPartyUserGestureSignal);
    }));
    EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://webkit.org/"]]);
}

#endif // PLATFORM(MAC)

struct IsolatedSiteStoreTestOptions {
    NSURL *resourceLoadStatisticsDirectory { nil };
    bool trackingPreventionEnabled { false };
    bool userSignalsEnabled { true };
};

static RetainPtr<WKWebsiteDataStore> persistentDataStore(const HTTPServer& server, NSURL *directory, IsolatedSiteStoreTestOptions options = { })
{
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithDirectory:directory]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    storeConfiguration.get().isolatedSiteStoreUserSignalsEnabled = options.userSignalsEnabled;
    if (options.resourceLoadStatisticsDirectory)
        storeConfiguration.get()._resourceLoadStatisticsDirectory = options.resourceLoadStatisticsDirectory;

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setHighValueFraudTargetDomainsForTesting:@[]];
    [dataStore _setResourceLoadStatisticsEnabled:options.trackingPreventionEnabled];
    return dataStore;
}

static std::pair<RetainPtr<WKWebView>, RetainPtr<TestNavigationDelegate>> webViewForDataStore(WKWebsiteDataStore *dataStore)
{
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore];

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:viewConfiguration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();
    return { WTF::move(webView), WTF::move(navigationDelegate) };
}

static NSDate *seededInteractionDate()
{
    // Old enough that a cleared range of an hour cannot cover it.
    return [NSDate dateWithTimeIntervalSinceNow:-30 * 24 * 3600];
}

static void writeResourceLoadStatisticsDatabase(NSURL *directory)
{
    // Seeds a tracking prevention database whose only interacted-with domain is webkit.org.
    NSFileManager *fileManager = [NSFileManager defaultManager];
    [fileManager createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:nil];

    NSURL *databaseFile = [directory URLByAppendingPathComponent:@"observations.db"];
    NSURL *sourceFile = [NSBundle.test_resourcesBundle URLForResource:@"basicITPDatabase" withExtension:@"db"];
    EXPECT_TRUE([fileManager fileExistsAtPath:sourceFile.path]);
    [fileManager copyItemAtPath:sourceFile.path toPath:databaseFile.path error:nil];

    auto database = makeUniqueRef<WebCore::SQLiteDatabase>();
    EXPECT_TRUE(database->open(databaseFile.path));
    auto statement = database->prepareStatement("UPDATE ObservedDomains SET hadUserInteraction = 1, mostRecentUserInteractionTime = ? WHERE registrableDomain = 'webkit.org'"_s);
    EXPECT_TRUE(!!statement);
    EXPECT_TRUE(statement->bindDouble(1, seededInteractionDate().timeIntervalSince1970) == SQLITE_OK);
    EXPECT_TRUE(statement->executeCommand());
    statement = nullptr;
    database->close();
}

TEST(IsolatedSiteStore, PersistsAcrossSessions)
{
    HTTPServer server({
        { "/example"_s, { "example as a top-level page"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"IsolatedSiteStorePersistsAcrossSessions");

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory);
        auto [webView, navigationDelegate] = webViewForDataStore(dataStore.get());

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [navigationDelegate waitForDidFinishNavigation];

        EXPECT_TRUE(isolatedSiteSignals(dataStore.get(), @"https://example.com/") & firstPartyVisitSignal);
    }

    // No web view this time, so the signal can only have come from the database.
    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory);
        EXPECT_TRUE(Util::waitFor([&] {
            return !!(isolatedSiteSignals(dataStore.get(), @"https://example.com/") & firstPartyVisitSignal);
        }));
        EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://webkit.org/"]]);
    }
}

static RetainPtr<NSArray<WKWebsiteDataRecord *>> isolatedSiteRecords(WKWebsiteDataStore *dataStore)
{
    __block RetainPtr<NSArray<WKWebsiteDataRecord *>> records;
    __block bool done = false;
    [dataStore fetchDataRecordsOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeIsolatedSiteRecord] completionHandler:^(NSArray<WKWebsiteDataRecord *> *fetchedRecords) {
        records = fetchedRecords;
        done = true;
    }];
    Util::run(&done);
    return records;
}

static RetainPtr<WKWebsiteDataRecord> isolatedSiteRecordForDisplayName(WKWebsiteDataStore *dataStore, NSString *displayName)
{
    RetainPtr records = isolatedSiteRecords(dataStore);
    for (WKWebsiteDataRecord *record in records.get()) {
        if ([record.displayName isEqualToString:displayName])
            return record;
    }
    return nil;
}

static void removeIsolatedSiteData(WKWebsiteDataStore *dataStore, NSArray<WKWebsiteDataRecord *> *records)
{
    __block bool done = false;
    [dataStore removeDataOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeIsolatedSiteRecord] forDataRecords:records completionHandler:^{
        done = true;
    }];
    Util::run(&done);
}

static void removeIsolatedSiteDataSince(WKWebsiteDataStore *dataStore, NSDate *modifiedSince)
{
    __block bool done = false;
    [dataStore removeDataOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeIsolatedSiteRecord] modifiedSince:modifiedSince completionHandler:^{
        done = true;
    }];
    Util::run(&done);
}

TEST(IsolatedSiteStore, DataRemoval)
{
    HTTPServer server({
        { "/example"_s, { "example as a top-level page"_s } },
        { "/webkit"_s, { "webkit as a top-level page"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"IsolatedSiteStoreDataRemoval");

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory);
        auto [webView, navigationDelegate] = webViewForDataStore(dataStore.get());

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [navigationDelegate waitForDidFinishNavigation];
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
        [navigationDelegate waitForDidFinishNavigation];

        RetainPtr exampleRecord = isolatedSiteRecordForDisplayName(dataStore.get(), @"example.com");
        EXPECT_NOT_NULL(exampleRecord.get());
        removeIsolatedSiteData(dataStore.get(), @[exampleRecord.get()]);

        EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://example.com/"]]);
        EXPECT_TRUE(isolatedSiteSignals(dataStore.get(), @"https://webkit.org/") & firstPartyVisitSignal);
    }

    // A store over the same database, so what the per-record removal did on disk is what is read back
    // here rather than what the previous store had in memory.
    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory);
        EXPECT_TRUE(Util::waitFor([&] {
            return !!(isolatedSiteSignals(dataStore.get(), @"https://webkit.org/") & firstPartyVisitSignal);
        }));
        EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://example.com/"]]);

        removeIsolatedSiteDataSince(dataStore.get(), [NSDate distantPast]);
        EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://webkit.org/"]]);
    }

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory);
        EXPECT_TRUE(Util::waitFor([&] {
            return ![dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://webkit.org/"]];
        }));
    }
}

TEST(IsolatedSiteStore, PartialDataRemovalAllowsImport)
{
    HTTPServer server({
        { "/example"_s, { "example as a top-level page"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"IsolatedSiteStorePartialRemoval");
    NSURL *statisticsDirectory = temporaryDirectoryForIsolatedSiteStoreTest(@"IsolatedSiteStorePartialRemovalITP");
    writeResourceLoadStatisticsDatabase(statisticsDirectory);

    // Clearing a time range says nothing about history predating this store, so unlike clearing
    // everything it must leave the import to happen on a later launch.
    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory, { .resourceLoadStatisticsDirectory = statisticsDirectory, .trackingPreventionEnabled = false });
        auto [webView, navigationDelegate] = webViewForDataStore(dataStore.get());

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [navigationDelegate waitForDidFinishNavigation];

        removeIsolatedSiteDataSince(dataStore.get(), [NSDate dateWithTimeIntervalSinceNow:-3600]);
    }

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory, { .resourceLoadStatisticsDirectory = statisticsDirectory, .trackingPreventionEnabled = true });
        EXPECT_TRUE(Util::waitFor([&] {
            return !!(isolatedSiteSignals(dataStore.get(), @"https://webkit.org/") & firstPartyVisitSignal);
        }));
        // Recorded within the cleared range, and not something the import brings back.
        EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://example.com/"]]);
    }
}

TEST(IsolatedSiteStore, DataRemovalDoesNotImport)
{
    HTTPServer server({
        { "/example"_s, { "example as a top-level page"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"IsolatedSiteStoreRemovalDoesNotImport");
    NSURL *statisticsDirectory = temporaryDirectoryForIsolatedSiteStoreTest(@"IsolatedSiteStoreRemovalDoesNotImportITP");
    writeResourceLoadStatisticsDatabase(statisticsDirectory);

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory, { .resourceLoadStatisticsDirectory = statisticsDirectory, .trackingPreventionEnabled = true });

        // The removal must also record the import as done, or the next launch brings the entries back.
        removeIsolatedSiteDataSince(dataStore.get(), [NSDate distantPast]);
        EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://webkit.org/"]]);
    }

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory, { .resourceLoadStatisticsDirectory = statisticsDirectory, .trackingPreventionEnabled = true });
        auto [webView, navigationDelegate] = webViewForDataStore(dataStore.get());

        // Waited on so that the check below cannot pass merely by being early.
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_TRUE(Util::waitFor([&] {
            return !!(isolatedSiteSignals(dataStore.get(), @"https://example.com/") & firstPartyVisitSignal);
        }));

        EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://webkit.org/"]]);
    }
}

TEST(IsolatedSiteStore, ImportsWhenTrackingPreventionIsTurnedOnLater)
{
    HTTPServer server({
        { "/example"_s, { "example as a top-level page"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"IsolatedSiteStoreImport");
    NSURL *statisticsDirectory = temporaryDirectoryForIsolatedSiteStoreTest(@"IsolatedSiteStoreImportITP");
    writeResourceLoadStatisticsDatabase(statisticsDirectory);

    // Tracking prevention is off, so the store must not record that it has imported.
    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory, { .resourceLoadStatisticsDirectory = statisticsDirectory, .trackingPreventionEnabled = false });
        auto [webView, navigationDelegate] = webViewForDataStore(dataStore.get());

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [navigationDelegate waitForDidFinishNavigation];

        EXPECT_TRUE(isolatedSiteSignals(dataStore.get(), @"https://example.com/") & firstPartyVisitSignal);
        EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://webkit.org/"]]);
    }

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory, { .resourceLoadStatisticsDirectory = statisticsDirectory, .trackingPreventionEnabled = true });
        EXPECT_TRUE(Util::waitFor([&] {
            return !!(isolatedSiteSignals(dataStore.get(), @"https://webkit.org/") & firstPartyVisitSignal);
        }));
        EXPECT_TRUE(isolatedSiteSignals(dataStore.get(), @"https://webkit.org/") & firstPartyUserGestureSignal);

        // Surviving a cleared range that does not reach back to the seeded interaction is what says
        // the entry carries that time rather than the time it was imported.
        removeIsolatedSiteDataSince(dataStore.get(), [NSDate dateWithTimeIntervalSinceNow:-3600]);
        EXPECT_TRUE(isolatedSiteSignals(dataStore.get(), @"https://webkit.org/") & firstPartyVisitSignal);
    }
}

TEST(IsolatedSiteStore, EvictsOneOfTwoTiedSitesWithinTier)
{
    HTTPServer server({
        { "/example"_s, { "example as a top-level page"_s } },
        { "/webkit"_s, { "webkit as a top-level page"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = webViewForIsolatedSiteStoreTest(server);
    WKWebsiteDataStore *dataStore = [webView configuration].websiteDataStore;
    [dataStore _setMaximumIsolatedSiteCountForTesting:1];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Both entries carry the same signal and the timestamp is rounded down to a day, so which one
    // is evicted is randomized; only their count is deterministic.
    bool exampleSurvived = !!(isolatedSiteSignals(dataStore, @"https://example.com/") & firstPartyVisitSignal);
    bool webkitSurvived = !!(isolatedSiteSignals(dataStore, @"https://webkit.org/") & firstPartyVisitSignal);
    EXPECT_TRUE(exampleSurvived != webkitSurvived);
}

#if PLATFORM(MAC)

TEST(IsolatedSiteStore, EvictsVisitOnlySiteBeforeGesturedSite)
{
    HTTPServer server({
        { "/example"_s, { "<body style='margin:0'><div style='width:300px;height:300px'></div></body>"_s } },
        { "/webkit"_s, { "webkit as a top-level page"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = webViewForIsolatedSiteStoreTest(server);
    WKWebsiteDataStore *dataStore = [webView configuration].websiteDataStore;
    [dataStore _setMaximumIsolatedSiteCountForTesting:1];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView sendClickAtPoint:NSMakePoint(100, 100)];
    [webView waitForPendingMouseEvents];
    EXPECT_TRUE(Util::waitFor([&] {
        return !!(isolatedSiteSignals(dataStore, @"https://example.com/") & firstPartyUserGestureSignal);
    }));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // webkit.org is the site visited more recently, but the gesture puts example.com in a tier that is
    // only evicted once the visit-only entries are gone.
    EXPECT_TRUE(isolatedSiteSignals(dataStore, @"https://example.com/") & firstPartyUserGestureSignal);
    EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://webkit.org/"]]);
}

#endif // PLATFORM(MAC)

TEST(IsolatedSiteStore, EvictionIsPersisted)
{
    HTTPServer server({
        { "/example"_s, { "example as a top-level page"_s } },
        { "/webkit"_s, { "webkit as a top-level page"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"IsolatedSiteStoreEvictionIsPersisted");
    RetainPtr<NSString> survivingDomain;

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory);
        [dataStore _setMaximumIsolatedSiteCountForTesting:1];
        auto [webView, navigationDelegate] = webViewForDataStore(dataStore.get());

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [navigationDelegate waitForDidFinishNavigation];
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
        [navigationDelegate waitForDidFinishNavigation];

        EXPECT_EQ(1u, [isolatedSiteRecords(dataStore.get()) count]);

        // Both entries are in the same tier and were updated on the same day, so which one survives
        // eviction is randomized; record it so the second session can check that eviction was persisted.
        bool exampleSurvived = !!(isolatedSiteSignals(dataStore.get(), @"https://example.com/") & firstPartyVisitSignal);
        survivingDomain = exampleSurvived ? @"https://example.com/" : @"https://webkit.org/";
    }

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory);
        EXPECT_EQ(1u, [isolatedSiteRecords(dataStore.get()) count]);
        EXPECT_TRUE(isolatedSiteSignals(dataStore.get(), survivingDomain.get()) & firstPartyVisitSignal);
    }
}

TEST(IsolatedSiteStore, EvictsLoadedSitesOverTheCap)
{
    HTTPServer server({
        { "/example"_s, { "example as a top-level page"_s } },
        { "/webkit"_s, { "webkit as a top-level page"_s } },
        { "/apple"_s, { "apple as a top-level page"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"IsolatedSiteStoreEvictionOnLoad");

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory);
        auto [webView, navigationDelegate] = webViewForDataStore(dataStore.get());

        for (NSString *url in @[@"https://example.com/example", @"https://webkit.org/webkit", @"https://apple.com/apple"]) {
            [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url]]];
            [navigationDelegate waitForDidFinishNavigation];
        }

        EXPECT_EQ(3u, [isolatedSiteRecords(dataStore.get()) count]);
    }

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory);
        [dataStore _setMaximumIsolatedSiteCountForTesting:1];
        EXPECT_EQ(1u, [isolatedSiteRecords(dataStore.get()) count]);
    }

    @autoreleasepool {
        RetainPtr dataStore = persistentDataStore(server, directory);
        EXPECT_EQ(1u, [isolatedSiteRecords(dataStore.get()) count]);
    }
}

TEST(IsolatedSiteStore, DisabledByDefault)
{
    HTTPServer server({
        { "/example"_s, { "example as a top-level page"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"IsolatedSiteStoreDisabledByDefault");
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithDirectory:directory]);
    EXPECT_FALSE(storeConfiguration.get().isolatedSiteStoreUserSignalsEnabled);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setHighValueFraudTargetDomainsForTesting:@[@"fraud-target.example"]];

    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];
    enableSiteIsolation(viewConfiguration.get());
    setFeatureEnabled(viewConfiguration.get(), @"SiteIsolationSharedProcessEnabled", true);
    setFeatureEnabled(viewConfiguration.get(), @"SiteIsolationHighValueFraudTargetDomainsEnabled", true);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:viewConfiguration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_NULL([dataStore _isolatedSiteSignalsForTesting:[NSURL URLWithString:@"https://example.com/"]]);
    EXPECT_EQ(0u, [isolatedSiteRecords(dataStore.get()) count]);

    constexpr NSUInteger highValueFraudTargetSignal = 1 << 3;
    EXPECT_EQ(highValueFraudTargetSignal, isolatedSiteSignals(dataStore.get(), @"https://fraud-target.example/"));
}

} // namespace TestWebKitAPI

struct DetectedLoginEvent {
    RetainPtr<NSString> domain;
    _WKLoginDetectionMethod method;
    BOOL isKnownHighValueDomain;
};

@interface TestLoginDetectionDelegate : NSObject <_WKWebsiteDataStoreDelegate>
@end

@implementation TestLoginDetectionDelegate {
@public
    Vector<DetectedLoginEvent> events;
}

- (void)websiteDataStore:(WKWebsiteDataStore *)dataStore didDetectPossibleLoginOnDomain:(NSString *)registrableDomain method:(_WKLoginDetectionMethod)method isKnownHighValueDomain:(BOOL)isKnownHighValueDomain
{
    events.append({ registrableDomain, method, isKnownHighValueDomain });
}

@end

namespace TestWebKitAPI {

static RetainPtr<TestWKWebView> testWebViewForDataStore(WKWebsiteDataStore *dataStore, TestNavigationDelegate *navigationDelegate)
{
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:viewConfiguration.get()]);
    webView.get().navigationDelegate = navigationDelegate;
    return webView;
}

TEST(LoginDetection, AutofillAndFiltering)
{
    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"LoginDetectionAutofill");
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithDirectory:directory]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setHighValueFraudTargetDomainsForTesting:@[@"high-value.example"]];
    RetainPtr delegate = adoptNS([TestLoginDetectionDelegate new]);
    dataStore.get()._delegate = delegate.get();

    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"LoginStatusAPIEnabled"]) {
            [viewConfiguration.get().preferences _setEnabled:YES forFeature:feature];
            break;
        }
    }
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:viewConfiguration.get()]);

    RetainPtr worldConfig = adoptNS([WKContentWorldConfiguration new]);
    worldConfig.get().autofillScriptingEnabled = YES;
    RetainPtr autofillWorld = [WKContentWorld worldWithConfiguration:worldConfig.get()];

    auto runAutofillJS = [&](TestWKWebView *targetWebView, NSString *script) {
        __block bool done = false;
        [targetWebView evaluateJavaScript:script inFrame:nil inContentWorld:autofillWorld.get() completionHandler:^(id, NSError *error) {
            EXPECT_NULL(error);
            done = true;
        }];
        Util::run(&done);
    };

    NSURL *url = [NSURL URLWithString:@"https://example.com/login"];
    [webView synchronouslyLoadHTMLString:@"<!DOCTYPE html><input id='name' type='text'><input id='password' type='password'>" baseURL:url];

    // First-party visit and non-password autofill must not fire.
    EXPECT_EQ(0u, delegate->events.size());
    runAutofillJS(webView.get(), @"document.getElementById('name').value = 'alice'; document.getElementById('name').autofilled = true;");
    [webView objectByEvaluatingJavaScript:@"true"];
    EXPECT_EQ(0u, delegate->events.size());

    // Password autofill fires once with isKnownHighValueDomain = NO.
    runAutofillJS(webView.get(), @"document.getElementById('password').value = 'secret'; document.getElementById('password').autofilled = true;");
    EXPECT_TRUE(Util::waitFor([&] {
        return delegate->events.size() == 1;
    }));
    EXPECT_WK_STREQ(@"example.com", delegate->events[0].domain.get());
    EXPECT_EQ(_WKLoginDetectionMethodAutofill, delegate->events[0].method);
    EXPECT_FALSE(delegate->events[0].isKnownHighValueDomain);

    // Another signal for the same site on the same committed load is deduplicated.
    __block bool done = false;
    [webView callAsyncJavaScript:@"await navigator.setStatus('logged-in'); return true;" arguments:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    Util::run(&done);
    EXPECT_EQ(1u, delegate->events.size());

    // Committing a new main-frame load clears per-load dedup and notifies again.
    [webView synchronouslyLoadHTMLString:@"<!DOCTYPE html><input id='password' type='password'>" baseURL:url];
    runAutofillJS(webView.get(), @"document.getElementById('password').value = 'secret'; document.getElementById('password').autofilled = true;");
    EXPECT_TRUE(Util::waitFor([&] {
        return delegate->events.size() == 2;
    }));
    EXPECT_WK_STREQ(@"example.com", delegate->events[1].domain.get());
    EXPECT_EQ(_WKLoginDetectionMethodAutofill, delegate->events[1].method);

    // Known high-value domains report isKnownHighValueDomain = YES.
    [webView synchronouslyLoadHTMLString:@"<!DOCTYPE html><input id='password' type='password'>" baseURL:[NSURL URLWithString:@"https://high-value.example/login"]];
    runAutofillJS(webView.get(), @"document.getElementById('password').value = 'secret'; document.getElementById('password').autofilled = true;");
    EXPECT_TRUE(Util::waitFor([&] {
        return delegate->events.size() == 3;
    }));
    EXPECT_WK_STREQ(@"high-value.example", delegate->events[2].domain.get());
    EXPECT_EQ(_WKLoginDetectionMethodAutofill, delegate->events[2].method);
    EXPECT_TRUE(delegate->events[2].isKnownHighValueDomain);

    // Non-public, IP literal, single-label intranet, and non-HTTP origins are ignored.
    for (NSString *ignoredURLString in @[@"https://localhost/login", @"http://127.0.0.1/login", @"http://192.168.1.1/login", @"http://printer.local/login", @"http://8.8.8.8/login", @"http://wiki/login", @"file:///login"]) {
        [webView synchronouslyLoadHTMLString:@"<!DOCTYPE html><input id='password' type='password'>" baseURL:[NSURL URLWithString:ignoredURLString]];
        runAutofillJS(webView.get(), @"document.getElementById('password').value = 'secret'; document.getElementById('password').autofilled = true;");
        [webView objectByEvaluatingJavaScript:@"true"];
    }
    EXPECT_EQ(3u, delegate->events.size());

    // Non-persistent stores still record to IsolatedSiteStore, but suppress the delegate callback.
    RetainPtr ephemeralConfig = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    ephemeralConfig.get().isolatedSiteStoreUserSignalsEnabled = YES;
    RetainPtr ephemeralStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:ephemeralConfig.get()]);
    [ephemeralStore _setHighValueFraudTargetDomainsForTesting:@[]];
    RetainPtr ephemeralDelegate = adoptNS([TestLoginDetectionDelegate new]);
    ephemeralStore.get()._delegate = ephemeralDelegate.get();

    RetainPtr ephemeralViewConfig = adoptNS([WKWebViewConfiguration new]);
    [ephemeralViewConfig setWebsiteDataStore:ephemeralStore.get()];
    RetainPtr ephemeralWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:ephemeralViewConfig.get()]);
    [ephemeralWebView synchronouslyLoadHTMLString:@"<!DOCTYPE html><input id='password' type='password'>" baseURL:url];
    runAutofillJS(ephemeralWebView.get(), @"document.getElementById('password').value = 'secret'; document.getElementById('password').autofilled = true;");

    constexpr NSUInteger autofillSignal = 1 << 0;
    EXPECT_TRUE(Util::waitFor([&] {
        return !!(isolatedSiteSignals(ephemeralStore.get(), @"https://example.com/") & autofillSignal);
    }));
    EXPECT_EQ(0u, ephemeralDelegate->events.size());
}

#if PLATFORM(MAC)

TEST(LoginDetection, PasswordTypingMainFrameAndSubframe)
{
    HTTPServer server({
        { "/main"_s, { "<body style='margin:0'><input id='text' type='text'><input id='pw' type='password'><br><iframe src='https://webkit.org/iframe' style='width:300px;height:100px;border:0'></iframe></body>"_s } },
        { "/iframe"_s, { "<body style='margin:0'><input id='subpw' type='password' style='width:200px;height:50px'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"LoginDetectionPasswordTyping");
    RetainPtr dataStore = persistentDataStore(server, directory);
    [dataStore _setHighValueFraudTargetDomainsForTesting:@[]];
    RetainPtr delegate = adoptNS([TestLoginDetectionDelegate new]);
    dataStore.get()._delegate = delegate.get();

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = testWebViewForDataStore(dataStore.get(), navigationDelegate.get());

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Typing into a non-password text field must not fire.
    [webView objectByEvaluatingJavaScript:@"document.getElementById('text').focus(); true"];
    [webView typeCharacter:'a'];
    [webView objectByEvaluatingJavaScript:@"true"];
    EXPECT_EQ(0u, delegate->events.size());

    // Typing multiple characters into a main-frame password field must fire once.
    [webView objectByEvaluatingJavaScript:@"document.getElementById('pw').focus(); true"];
    [webView typeCharacter:'s'];
    [webView typeCharacter:'e'];
    [webView typeCharacter:'c'];

    EXPECT_TRUE(Util::waitFor([&] {
        return delegate->events.size() == 1;
    }));
    EXPECT_WK_STREQ(@"example.com", delegate->events[0].domain.get());
    EXPECT_EQ(_WKLoginDetectionMethodPassword, delegate->events[0].method);
    EXPECT_FALSE(delegate->events[0].isKnownHighValueDomain);

    constexpr NSUInteger passwordInputSignal = 1 << 4;
    EXPECT_TRUE(isolatedSiteSignals(dataStore.get(), @"https://example.com/") & passwordInputSignal);

    // Clicking and typing into a cross-site iframe password field must report the iframe's domain.
    NSArray<NSNumber *> *coords = [webView objectByEvaluatingJavaScript:@"(() => { const r = document.querySelector('iframe').getBoundingClientRect(); return [r.left + 40, r.top + 25]; })()"];
    [webView sendClickAtPoint:NSMakePoint(coords[0].doubleValue, [webView frame].size.height - coords[1].doubleValue)];
    [webView waitForPendingMouseEvents];
    [webView typeCharacter:'p'];
    [webView typeCharacter:'w'];

    EXPECT_TRUE(Util::waitFor([&] {
        return delegate->events.size() == 2;
    }));
    EXPECT_WK_STREQ(@"webkit.org", delegate->events[1].domain.get());
    EXPECT_EQ(_WKLoginDetectionMethodPassword, delegate->events[1].method);
    EXPECT_FALSE(delegate->events[1].isKnownHighValueDomain);
    EXPECT_TRUE(isolatedSiteSignals(dataStore.get(), @"https://webkit.org/") & passwordInputSignal);
}

#endif // PLATFORM(MAC)

TEST(LoginDetection, LoginStatusAPI)
{
    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"LoginDetectionLoginStatus");
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithDirectory:directory]);
    storeConfiguration.get().isolatedSiteStoreUserSignalsEnabled = YES;
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setHighValueFraudTargetDomainsForTesting:@[]];
    RetainPtr delegate = adoptNS([TestLoginDetectionDelegate new]);
    dataStore.get()._delegate = delegate.get();

    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"LoginStatusAPIEnabled"]) {
            [viewConfiguration.get().preferences _setEnabled:YES forFeature:feature];
            break;
        }
    }
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:viewConfiguration.get()]);
    [webView synchronouslyLoadHTMLString:@"<!DOCTYPE html>main" baseURL:[NSURL URLWithString:@"https://example.com/"]];

    // Setting logged-out must not notify the delegate.
    __block bool done = false;
    [webView callAsyncJavaScript:@"await navigator.setStatus('logged-out'); return true;" arguments:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    Util::run(&done);
    EXPECT_EQ(0u, delegate->events.size());

    // Setting logged-in notifies the delegate and records Signal::LoginStatus.
    done = false;
    [webView callAsyncJavaScript:@"await navigator.setStatus('logged-in'); return true;" arguments:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    Util::run(&done);

    EXPECT_TRUE(Util::waitFor([&] {
        return delegate->events.size() == 1;
    }));
    EXPECT_WK_STREQ(@"example.com", delegate->events[0].domain.get());
    EXPECT_EQ(_WKLoginDetectionMethodLoginStatus, delegate->events[0].method);
    EXPECT_FALSE(delegate->events[0].isKnownHighValueDomain);

    constexpr NSUInteger loginStatusSignal = 1 << 7;
    EXPECT_TRUE(isolatedSiteSignals(dataStore.get(), @"https://example.com/") & loginStatusSignal);
}

TEST(LoginDetection, OAuthRedirectFlow)
{
    HTTPServer server({
        { "/home"_s, { "<!DOCTYPE html>rp home"_s } },
        // Initial IdP URL with client_id immediately 302s to a sign-in page without client_id.
        { "/auth?client_id=123"_s, { 302, { { "Location"_s, "https://idp.example/signin"_s } }, ""_s } },
        { "/signin"_s, { "<!DOCTYPE html>idp signin"_s } },
        { "/step2"_s, { "<!DOCTYPE html>idp step 2"_s } },
        { "/step3"_s, { "<!DOCTYPE html>idp step 3"_s } },
        { "/step4"_s, { "<!DOCTYPE html>idp step 4"_s } },
        { "/callback?code=secret"_s, { "<!DOCTYPE html>rp callback"_s } },
        { "/callback?code=toolate"_s, { "<!DOCTYPE html>rp callback"_s } },
        { "/callback"_s, { "<!DOCTYPE html>rp callback"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"LoginDetectionOAuthRedirect");
    RetainPtr dataStore = persistentDataStore(server, directory);
    [dataStore _setHighValueFraudTargetDomainsForTesting:@[]];
    RetainPtr delegate = adoptNS([TestLoginDetectionDelegate new]);
    dataStore.get()._delegate = delegate.get();

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = testWebViewForDataStore(dataStore.get(), navigationDelegate.get());

    // Authorization code flow across an initial 302 redirect.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://rp.example/home"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://idp.example/auth?client_id=123"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(0u, delegate->events.size());
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://rp.example/callback?code=secret"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_EQ(1u, delegate->events.size());
    EXPECT_WK_STREQ(@"rp.example", delegate->events[0].domain.get());
    EXPECT_EQ(_WKLoginDetectionMethodOAuth, delegate->events[0].method);
    EXPECT_FALSE(delegate->events[0].isKnownHighValueDomain);
    constexpr NSUInteger oauthSignal = 1 << 5;
    EXPECT_TRUE(isolatedSiteSignals(dataStore.get(), @"https://rp.example/") & oauthSignal);

    // Implicit flow with completion token in URL fragment.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://idp.example/auth?client_id=123"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://rp2.example/callback#state=ok&access_token=tok"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_EQ(2u, delegate->events.size());
    EXPECT_WK_STREQ(@"rp2.example", delegate->events[1].domain.get());
    EXPECT_EQ(_WKLoginDetectionMethodOAuth, delegate->events[1].method);

    // Exceeding the navigation limit cancels the in-flight flow.
    for (NSString *urlString in @[@"https://idp.example/auth?client_id=123", @"https://idp.example/step2", @"https://idp.example/step3", @"https://idp.example/step4", @"https://rp3.example/callback?code=toolate"]) {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:urlString]]];
        [navigationDelegate waitForDidFinishNavigation];
    }
    EXPECT_EQ(2u, delegate->events.size());
}

TEST(LoginDetection, OAuthPopupFlow)
{
    HTTPServer server({
        { "/home"_s, { "<!DOCTYPE html>rp home"_s } },
        { "/other"_s, { "<!DOCTYPE html>other"_s } },
        { "/store"_s, { "<!DOCTYPE html>shopping"_s } },
        { "/auth?client_id=123"_s, { "<!DOCTYPE html>idp popup"_s } },
        { "/auth?client_id=456"_s, { "<!DOCTYPE html>idp popup 2"_s } },
        { "/verify"_s, { "<!DOCTYPE html>sso verify"_s } },
        { "/callback?code=secret"_s, { "<!DOCTYPE html>callback"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *directory = temporaryDirectoryForIsolatedSiteStoreTest(@"LoginDetectionOAuthPopup");
    RetainPtr dataStore = persistentDataStore(server, directory, { .userSignalsEnabled = false });
    [dataStore _setHighValueFraudTargetDomainsForTesting:@[]];
    RetainPtr delegate = adoptNS([TestLoginDetectionDelegate new]);
    dataStore.get()._delegate = delegate.get();

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr openerView = testWebViewForDataStore(dataStore.get(), navigationDelegate.get());
    openerView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    __block RetainPtr<TestWKWebView> popupView;
    __block RetainPtr<TestNavigationDelegate> popupNavDelegate = adoptNS([TestNavigationDelegate new]);
    [popupNavDelegate allowAnyTLSCertificate];
    __block bool popupClosed = false;

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        popupView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400) configuration:configuration]);
        popupView.get().navigationDelegate = popupNavDelegate.get();
        popupView.get().UIDelegate = uiDelegate.get();
        return popupView.get();
    };
    uiDelegate.get().webViewDidClose = ^(WKWebView *) {
        popupClosed = true;
    };
    openerView.get().UIDelegate = uiDelegate.get();

    // Case 1: User closes popup without script window.close() -> must not fire.
    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://rp-abandoned.example/home"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [openerView objectByEvaluatingJavaScript:@"window.open('https://idp.example/auth?client_id=123', 'oauth1'); true"];
    [popupNavDelegate waitForDidFinishNavigation];
    [popupView _close];
    popupView = nil;
    EXPECT_EQ(0u, delegate->events.size());

    // Case 2: Opener navigates away before popup closes via window.close() -> must not fire.
    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://rp-navigated.example/home"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [openerView objectByEvaluatingJavaScript:@"window.open('https://idp.example/auth?client_id=123', 'oauth2'); true"];
    [popupNavDelegate waitForDidFinishNavigation];
    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://other.example/other"]]];
    [navigationDelegate waitForDidFinishNavigation];
    popupClosed = false;
    [popupView evaluateJavaScript:@"window.close()" completionHandler:nil];
    Util::run(&popupClosed);
    popupView = nil;
    EXPECT_EQ(0u, delegate->events.size());

    // Case 3: Popup opened with noopener closes via window.close() -> must not fire.
    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://rp-noopener.example/home"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [openerView objectByEvaluatingJavaScript:@"window.open('https://idp.example/auth?client_id=123', 'oauth3', 'noopener'); true"];
    [popupNavDelegate waitForDidFinishNavigation];
    popupClosed = false;
    [popupView evaluateJavaScript:@"window.close()" completionHandler:nil];
    Util::run(&popupClosed);
    popupView = nil;
    EXPECT_EQ(0u, delegate->events.size());

    // Case 4: Non-OAuth popup then same-tab OAuth flow reports shopping.example, not social.example.
    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://social.example/home"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [openerView objectByEvaluatingJavaScript:@"window.open('https://shopping.example/store', 'oauth4'); true"];
    [popupNavDelegate waitForDidFinishNavigation];
    [popupView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://idp.example/auth?client_id=123"]]];
    [popupNavDelegate waitForDidFinishNavigation];
    [popupView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://shopping.example/callback?code=secret"]]];
    [popupNavDelegate waitForDidFinishNavigation];
    [popupView _close];
    popupView = nil;

    EXPECT_EQ(1u, delegate->events.size());
    EXPECT_WK_STREQ(@"shopping.example", delegate->events[0].domain.get());
    EXPECT_EQ(_WKLoginDetectionMethodOAuth, delegate->events[0].method);

    // Case 5: Commit-path completion clears m_popupOpener so a later script close does not fire.
    [openerView objectByEvaluatingJavaScript:@"window.open('https://idp.example/auth?client_id=123', 'oauth5'); true"];
    [popupNavDelegate waitForDidFinishNavigation];
    [popupView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://other-rp.example/callback?code=secret"]]];
    [popupNavDelegate waitForDidFinishNavigation];
    EXPECT_EQ(2u, delegate->events.size());
    EXPECT_WK_STREQ(@"other-rp.example", delegate->events[1].domain.get());

    [popupView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://idp.example/auth?client_id=456"]]];
    [popupNavDelegate waitForDidFinishNavigation];
    popupClosed = false;
    [popupView evaluateJavaScript:@"window.close()" completionHandler:nil];
    Util::run(&popupClosed);
    popupView = nil;
    EXPECT_EQ(2u, delegate->events.size());

    // Case 6: Popup hops through another domain before window.close() while opener stays on rp.example.
    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://rp.example/home"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [openerView objectByEvaluatingJavaScript:@"window.open('https://idp.example/auth?client_id=123', 'oauth6'); true"];
    [popupNavDelegate waitForDidFinishNavigation];
    [popupView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://sso.example/verify"]]];
    [popupNavDelegate waitForDidFinishNavigation];
    popupClosed = false;
    [popupView evaluateJavaScript:@"window.close()" completionHandler:nil];
    Util::run(&popupClosed);

    EXPECT_EQ(3u, delegate->events.size());
    EXPECT_WK_STREQ(@"rp.example", delegate->events[2].domain.get());
    EXPECT_EQ(_WKLoginDetectionMethodOAuth, delegate->events[2].method);
    EXPECT_FALSE(delegate->events[2].isKnownHighValueDomain);
}

} // namespace TestWebKitAPI
