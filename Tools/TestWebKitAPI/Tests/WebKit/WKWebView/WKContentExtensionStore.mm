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

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "TestURLSchemeHandler.h"
#import <WebKit/WKContentRuleList.h>
#import <WebKit/WKContentRuleListStorePrivate.h>
#import <WebKit/WKFoundation.h>
#import <WebKit/WKHTTPCookieStorePrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKUserContentControllerPrivate.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKContentRuleListAction.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <wtf/RetainPtr.h>
#import <wtf/StdLibExtras.h>
#import <wtf/Vector.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/WTFString.h>

static RetainPtr<NSURL>& testStoreURL()
{
    static RetainPtr<NSURL> url;
    return url;
}

static RetainPtr<WKContentRuleListStore>& testStore()
{
    static RetainPtr<WKContentRuleListStore> store;
    return store;
}

// Each test uses its own store, backed by a unique temporary directory, so that tests can safely run in parallel.
static WKContentRuleListStore *testRuleListStore()
{
    return testStore().get();
}

class WKContentRuleListStoreTest : public testing::Test {
public:
    void SetUp() override
    {
        testStoreURL() = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"ContentRuleListTest-%@", NSUUID.UUID.UUIDString]] isDirectory:YES];
        testStore() = [WKContentRuleListStore storeWithURL:testStoreURL().get()];
    }

    void TearDown() override
    {
        testStore() = nil;
        [NSFileManager.defaultManager removeItemAtURL:testStoreURL().get() error:nil];
        testStoreURL() = nil;
    }
};

static NSString *basicFilter = @"[{\"action\":{\"type\":\"block\"},\"trigger\":{\"url-filter\":\".*webkit.org\"}}]";

TEST_F(WKContentRuleListStoreTest, Compile)
{
    __block bool doneCompiling = false;
    [testRuleListStore() compileContentRuleListForIdentifier:@"TestRuleList" encodedContentRuleList:basicFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
    
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);

        doneCompiling = true;
    }];
    TestWebKitAPI::Util::run(&doneCompiling);
}

static NSString *invalidFilter = @"[";

static void checkDomain(NSError *error)
{
    EXPECT_STREQ([[error domain] UTF8String], [WKErrorDomain UTF8String]);
}

TEST_F(WKContentRuleListStoreTest, InvalidRuleList)
{
    __block bool doneCompiling = false;
    [testRuleListStore() compileContentRuleListForIdentifier:@"TestRuleList" encodedContentRuleList:invalidFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
    
        EXPECT_NULL(filter);
        EXPECT_NOT_NULL(error);
        checkDomain(error);
        EXPECT_EQ(error.code, WKErrorContentRuleListStoreCompileFailed);
        EXPECT_STREQ("Rule list compilation failed: Failed to parse the JSON String.", [[error helpAnchor] UTF8String]);

        doneCompiling = true;
    }];
    TestWebKitAPI::Util::run(&doneCompiling);
}

TEST_F(WKContentRuleListStoreTest, Lookup)
{
    __block bool doneCompiling = false;
    [testRuleListStore() compileContentRuleListForIdentifier:@"TestRuleList" encodedContentRuleList:basicFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
    
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);

        doneCompiling = true;
    }];
    TestWebKitAPI::Util::run(&doneCompiling);

    __block bool doneLookingUp = false;
    [testRuleListStore() lookUpContentRuleListForIdentifier:@"TestRuleList" completionHandler:^(WKContentRuleList *filter, NSError *error) {

        EXPECT_STREQ(filter.identifier.UTF8String, "TestRuleList");
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);

        doneLookingUp = true;
    }];
    TestWebKitAPI::Util::run(&doneLookingUp);
}

TEST_F(WKContentRuleListStoreTest, EncodedIdentifier)
{
    // FIXME: U+00C4 causes problems here. Using the output of encodeForFileName with
    // the filesystem changes it to U+0041 followed by U+0308
    NSString *identifier = @":;%25%+25И😍";
    __block bool done = false;
    [testRuleListStore() compileContentRuleListForIdentifier:identifier encodedContentRuleList:basicFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {

        EXPECT_STREQ(filter.identifier.UTF8String, identifier.UTF8String);

        [testRuleListStore() getAvailableContentRuleListIdentifiers:^(NSArray<NSString *> *identifiers) {
            EXPECT_EQ(identifiers.count, 1u);
            EXPECT_EQ(identifiers[0].length, identifier.length);
            EXPECT_STREQ(identifiers[0].UTF8String, identifier.UTF8String);

            done = true;
        }];
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST_F(WKContentRuleListStoreTest, NonExistingIdentifierLookup)
{
    __block bool doneLookingUp = false;
    [testRuleListStore() lookUpContentRuleListForIdentifier:@"DoesNotExist" completionHandler:^(WKContentRuleList *filter, NSError *error) {
    
        EXPECT_NULL(filter);
        EXPECT_NOT_NULL(error);
        checkDomain(error);
        EXPECT_EQ(error.code, WKErrorContentRuleListStoreLookUpFailed);
        EXPECT_STREQ("Rule list lookup failed: Unspecified error during lookup.", [[error helpAnchor] UTF8String]);
        
        doneLookingUp = true;
    }];
    TestWebKitAPI::Util::run(&doneLookingUp);
}

TEST_F(WKContentRuleListStoreTest, VersionMismatch)
{
    __block bool doneCompiling = false;
    [testRuleListStore() compileContentRuleListForIdentifier:@"TestRuleList" encodedContentRuleList:basicFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);

        doneCompiling = true;
    }];

    TestWebKitAPI::Util::run(&doneCompiling);

    [testRuleListStore() _invalidateContentRuleListVersionForIdentifier:@"TestRuleList"];

    __block bool doneLookingUp = false;
    [testRuleListStore() lookUpContentRuleListForIdentifier:@"TestRuleList" completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);

        doneLookingUp = true;
    }];

    TestWebKitAPI::Util::run(&doneLookingUp);

    __block bool doneGettingSource = false;
    [testRuleListStore() _getContentRuleListSourceForIdentifier:@"TestRuleList" completionHandler:^(NSString* source) {
        EXPECT_NOT_NULL(source);
        EXPECT_NS_EQUAL(source, basicFilter);

        doneGettingSource = true;
    }];

    TestWebKitAPI::Util::run(&doneGettingSource);
}

static NSURL *storedRuleListFileURL(NSString *identifier)
{
    return [testStoreURL() URLByAppendingPathComponent:[@"ContentRuleList-" stringByAppendingString:identifier]];
}

static uint32_t fileVersionOfRuleList(NSURL *fileURL)
{
    RetainPtr data = [NSData dataWithContentsOfURL:fileURL];
    uint32_t version = 0;
    if (data.get().length >= sizeof(version))
        [data getBytes:&version length:sizeof(version)];
    return version;
}

static void compileTestRuleList(NSString *identifier, NSString *encodedContentRuleList)
{
    __block bool doneCompiling = false;
    [testRuleListStore() compileContentRuleListForIdentifier:identifier encodedContentRuleList:encodedContentRuleList completionHandler:^(WKContentRuleList *ruleList, NSError *error) {
        EXPECT_NOT_NULL(ruleList);
        EXPECT_NULL(error);

        doneCompiling = true;
    }];

    TestWebKitAPI::Util::run(&doneCompiling);
}

// Writes a rule list from an older file version outside the store's own naming scheme, like a web extension's declarativeNetRequest rules.
static RetainPtr<NSURL> makeStaleRuleListFile(NSString *encodedContentRuleList, NSString *fileName)
{
    compileTestRuleList(@"StaleRuleList", encodedContentRuleList);
    [testRuleListStore() _invalidateContentRuleListVersionForIdentifier:@"StaleRuleList"];

    RetainPtr directoryURL = [testStoreURL() URLByAppendingPathComponent:@"ExternalRuleLists" isDirectory:YES];
    [NSFileManager.defaultManager createDirectoryAtURL:directoryURL.get() withIntermediateDirectories:YES attributes:nil error:nil];

    RetainPtr fileURL = [directoryURL URLByAppendingPathComponent:fileName];
    NSError *copyError = nil;
    [NSFileManager.defaultManager copyItemAtURL:storedRuleListFileURL(@"StaleRuleList") toURL:fileURL.get() error:&copyError];
    EXPECT_NULL(copyError);

    return fileURL;
}

static void checkVersionMismatchRecompilesFileAtLookupPath(NSString *encodedContentRuleList, BOOL cssSelectorsAllowed)
{
    compileTestRuleList(@"CurrentRuleList", encodedContentRuleList);
    uint32_t currentVersion = fileVersionOfRuleList(storedRuleListFileURL(@"CurrentRuleList"));

    RetainPtr staleFileURL = makeStaleRuleListFile(encodedContentRuleList, @"DeclarativeNetRequestContentRuleList.data");
    EXPECT_NE(fileVersionOfRuleList(staleFileURL.get()), currentVersion);

    __block bool doneLookingUp = false;
    [testRuleListStore() _lookUpContentRuleListFileAtURL:staleFileURL.get() identifier:@"ExtensionRuleList" cssSelectorsAllowed:cssSelectorsAllowed completionHandler:^(WKContentRuleList *ruleList, NSError *error) {
        EXPECT_NOT_NULL(ruleList);
        EXPECT_NULL(error);

        doneLookingUp = true;
    }];

    TestWebKitAPI::Util::run(&doneLookingUp);

    EXPECT_EQ(fileVersionOfRuleList(staleFileURL.get()), currentVersion);
    EXPECT_FALSE([NSFileManager.defaultManager fileExistsAtPath:storedRuleListFileURL(@"ExtensionRuleList").path]);
}

TEST_F(WKContentRuleListStoreTest, VersionMismatchRecompilesFileAtLookupPath)
{
    checkVersionMismatchRecompilesFileAtLookupPath(basicFilter, YES);
}

TEST_F(WKContentRuleListStoreTest, VersionMismatchRecompilesFileAtLookupPathWithoutCSSSelectors)
{
    checkVersionMismatchRecompilesFileAtLookupPath(basicFilter, NO);
}

TEST_F(WKContentRuleListStoreTest, CorruptHeaderEmpty)
{
    __block bool doneCompiling = false;
    [testRuleListStore() compileContentRuleListForIdentifier:@"TestRuleList" encodedContentRuleList:basicFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);

        doneCompiling = true;
    }];

    TestWebKitAPI::Util::run(&doneCompiling);

    [testRuleListStore() _corruptContentRuleListHeaderForIdentifier:@"TestRuleList" usingCurrentVersion:NO];

    __block bool doneLookingUp = false;
    [testRuleListStore() lookUpContentRuleListForIdentifier:@"TestRuleList" completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NULL(filter);
        EXPECT_NOT_NULL(error);
        checkDomain(error);
        EXPECT_EQ(error.code, WKErrorContentRuleListStoreVersionMismatch);
        EXPECT_NS_EQUAL(error.helpAnchor, @"Rule list lookup failed: Version of file does not match version of interpreter.");

        doneLookingUp = true;
    }];

    TestWebKitAPI::Util::run(&doneLookingUp);

    __block bool doneGettingSource = false;
    [testRuleListStore() _getContentRuleListSourceForIdentifier:@"TestRuleList" completionHandler:^(NSString* source) {
        EXPECT_NULL(source);

        doneGettingSource = true;
    }];

    TestWebKitAPI::Util::run(&doneGettingSource);
}

TEST_F(WKContentRuleListStoreTest, CorruptHeaderRandom)
{
    __block bool doneCompiling = false;
    [testRuleListStore() compileContentRuleListForIdentifier:@"TestRuleList" encodedContentRuleList:basicFilter completionHandler:^(WKContentRuleList *filter, NSError *error)
    {
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);

        doneCompiling = true;
    }];

    TestWebKitAPI::Util::run(&doneCompiling);

    [testRuleListStore() _corruptContentRuleListHeaderForIdentifier:@"TestRuleList" usingCurrentVersion:YES];

    __block bool doneLookingUp = false;
    [testRuleListStore() lookUpContentRuleListForIdentifier:@"TestRuleList" completionHandler:^(WKContentRuleList *filter, NSError *error)
    {
        EXPECT_NULL(filter);
        EXPECT_NOT_NULL(error);
        checkDomain(error);
        EXPECT_EQ(error.code, WKErrorContentRuleListStoreLookUpFailed);
        EXPECT_NS_EQUAL(error.helpAnchor, @"Rule list lookup failed: Unspecified error during lookup.");

        doneLookingUp = true;
    }];

    TestWebKitAPI::Util::run(&doneLookingUp);

    __block bool doneGettingSource = false;
    [testRuleListStore() _getContentRuleListSourceForIdentifier:@"TestRuleList" completionHandler:^(NSString* source) {
        EXPECT_NULL(source);

        doneGettingSource = true;
    }];

    TestWebKitAPI::Util::run(&doneGettingSource);
}

static void expectLookUpToFailAfterCorruptingActionsMatchingEverything(NSString *contentBlocker)
{
    __block bool doneCompiling = false;
    [testRuleListStore() compileContentRuleListForIdentifier:@"CorruptURLFilter" encodedContentRuleList:contentBlocker completionHandler:^(WKContentRuleList *filter, NSError *error) {

        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);

        doneCompiling = true;
    }];
    TestWebKitAPI::Util::run(&doneCompiling);
    [testRuleListStore() _corruptContentRuleListActionsMatchingEverythingForIdentifier:@"CorruptURLFilter"];

    __block bool doneLookingUp = false;
    [testRuleListStore() lookUpContentRuleListForIdentifier:@"CorruptURLFilter" completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NULL(filter);
        EXPECT_NOT_NULL(error);
        checkDomain(error);
        EXPECT_EQ(error.code, WKErrorContentRuleListStoreLookUpFailed);
        EXPECT_NS_EQUAL(error.helpAnchor, @"Rule list lookup failed: Unspecified error during lookup.");

        doneLookingUp = true;
    }];
    TestWebKitAPI::Util::run(&doneLookingUp);
}

TEST_F(WKContentRuleListStoreTest, CorruptURLFilter)
{
    expectLookUpToFailAfterCorruptingActionsMatchingEverything(@"[{\"action\":{\"type\":\"css-display-none\",\"selector\":\".hidden\"},\"trigger\":{\"url-filter\":\".*\"}}]");
}

TEST_F(WKContentRuleListStoreTest, CorruptURLFilterWithFlags)
{
    // The resource type gives the universal action flags, which are validated separately.
    expectLookUpToFailAfterCorruptingActionsMatchingEverything(@"[{\"action\":{\"type\":\"block\"},\"trigger\":{\"url-filter\":\".*\",\"resource-type\":[\"image\"]}}]");
}

TEST_F(WKContentRuleListStoreTest, InvalidHeader)
{
    __block bool doneCompiling = false;
    [testRuleListStore() compileContentRuleListForIdentifier:@"TestRuleList" encodedContentRuleList:basicFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);

        doneCompiling = true;
    }];

    TestWebKitAPI::Util::run(&doneCompiling);

    [testRuleListStore() _invalidateContentRuleListHeaderForIdentifier:@"TestRuleList"];

    __block bool doneLookingUp = false;
    [testRuleListStore() lookUpContentRuleListForIdentifier:@"TestRuleList" completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NULL(filter);
        EXPECT_NOT_NULL(error);
        checkDomain(error);
        EXPECT_EQ(error.code, WKErrorContentRuleListStoreVersionMismatch);
        EXPECT_NS_EQUAL(error.helpAnchor, @"Rule list lookup failed: Version of file does not match version of interpreter.");

        doneLookingUp = true;
    }];

    TestWebKitAPI::Util::run(&doneLookingUp);

    __block bool doneGettingSource = false;
    [testRuleListStore() _getContentRuleListSourceForIdentifier:@"TestRuleList" completionHandler:^(NSString* source) {
        EXPECT_NULL(source);

        doneGettingSource = true;
    }];

    TestWebKitAPI::Util::run(&doneGettingSource);
}

TEST_F(WKContentRuleListStoreTest, Removal)
{
    __block bool doneCompiling = false;
    [testRuleListStore() compileContentRuleListForIdentifier:@"TestRuleList" encodedContentRuleList:basicFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
    
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);

        doneCompiling = true;
    }];
    TestWebKitAPI::Util::run(&doneCompiling);

    __block bool doneRemoving = false;
    [testRuleListStore() removeContentRuleListForIdentifier:@"TestRuleList" completionHandler:^(NSError *error) {
        EXPECT_NULL(error);

        doneRemoving = true;
    }];
    TestWebKitAPI::Util::run(&doneRemoving);
}

#if CPU(ARM64) && defined(NDEBUG)
// FIXME: The code below crashes on arm64e release builds.
// See rdar://95391568 and rdar://95247117
TEST_F(WKContentRuleListStoreTest, DISABLED_CrossOriginCookieBlocking)
#else
TEST_F(WKContentRuleListStoreTest, CrossOriginCookieBlocking)
#endif
{
    using namespace TestWebKitAPI;

    auto cookiePresentWhenBlocking = [] (bool blockCookies) {

        std::optional<bool> requestHadCookieResult;

        HTTPServer server(HTTPServer::UseCoroutines::Yes, [&] (Connection connection) -> ConnectionTask {
            while (true) {
                auto request = co_await connection.awaitableReceiveHTTPRequest();
                auto path = HTTPServer::parsePath(request);
                std::optional<bool> pendingCookieResult;
                auto response = [&] {
                    if (path == "/com"_s)
                        return HTTPResponse({ { "Set-Cookie"_s, "testCookie=42; Path=/; SameSite=None; Secure"_s } }, "<script>alert('hi')</script>"_s);
                    if (path == "/org"_s)
                        return HTTPResponse("<script>fetch('https://example.com/cookie-check', {credentials: 'include'})</script>"_s);
                    if (path == "/cookie-check"_s) {
                        pendingCookieResult = contains(request.span(), "Cookie: testCookie=42"_span);
                        return HTTPResponse("hi"_s);
                    }
                    RELEASE_ASSERT_NOT_REACHED();
                }();
                co_await connection.awaitableSend(response.serialize());
                if (pendingCookieResult)
                    requestHadCookieResult = pendingCookieResult;
            }
        }, HTTPServer::Protocol::HttpsProxy);

        RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
        [storeConfiguration setAllowsServerPreconnect:NO];
        [storeConfiguration setProxyConfiguration:@{
            (NSString *)kCFStreamPropertyHTTPSProxyHost: @"127.0.0.1",
            (NSString *)kCFStreamPropertyHTTPSProxyPort: @(server.port())
        }];

        RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
        [dataStore _setResourceLoadStatisticsEnabled:NO];
        __block bool setPolicy { false };
        [dataStore.get().httpCookieStore _setCookieAcceptPolicy:NSHTTPCookieAcceptPolicyAlways completionHandler:^{
            setPolicy = true;
        }];
        Util::run(&setPolicy);

        RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
        [viewConfiguration setWebsiteDataStore:dataStore.get()];

        if (blockCookies) {
            __block bool doneCompiling { false };
            NSString *json = @"[{\"action\":{\"type\":\"block-cookies\"},\"trigger\":{\"url-filter\":\"cookie-check\"}}]";
            [testRuleListStore() compileContentRuleListForIdentifier:@"TestBlockCookies" encodedContentRuleList:json completionHandler:^(WKContentRuleList *compiledRuleList, NSError *error) {
                EXPECT_FALSE(error);
                [[viewConfiguration userContentController] addContentRuleList:compiledRuleList];
                doneCompiling = true;
            }];
            TestWebKitAPI::Util::run(&doneCompiling);
        }

        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:viewConfiguration.get()]);
        RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
        delegate.get().didReceiveAuthenticationChallenge = ^(WKWebView *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
            completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
        };
        webView.get().navigationDelegate = delegate.get();

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/com"]]];
        [delegate waitForDidFinishNavigation];

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.org/org"]]];
        while (!requestHadCookieResult)
            Util::spinRunLoop();
        return *requestHadCookieResult;
    };

    EXPECT_FALSE(cookiePresentWhenBlocking(true));
    EXPECT_TRUE(cookiePresentWhenBlocking(false));
}

TEST_F(WKContentRuleListStoreTest, NonExistingIdentifierRemove)
{
    __block bool doneRemoving = false;
    [testRuleListStore() removeContentRuleListForIdentifier:@"DoesNotExist" completionHandler:^(NSError *error) {
        EXPECT_NOT_NULL(error);
        checkDomain(error);
        EXPECT_EQ(error.code, WKErrorContentRuleListStoreRemoveFailed);
        EXPECT_STREQ("Rule list removal failed: Unspecified error during remove.", [[error helpAnchor] UTF8String]);

        doneRemoving = true;
    }];
    TestWebKitAPI::Util::run(&doneRemoving);
}

TEST_F(WKContentRuleListStoreTest, NonDefaultStore)
{
    NSURL *tempDir = [testStoreURL() URLByAppendingPathComponent:@"NonDefaultStore" isDirectory:YES];
    WKContentRuleListStore *store = [WKContentRuleListStore storeWithURL:tempDir];
    NSString *identifier = @"TestRuleList";
    NSString *fileName = @"ContentRuleList-TestRuleList";

    __block bool doneGettingAvailableIdentifiers = false;
    [store getAvailableContentRuleListIdentifiers:^(NSArray<NSString *> *identifiers) {
        EXPECT_NOT_NULL(identifiers);
        EXPECT_EQ(identifiers.count, 0u);
        doneGettingAvailableIdentifiers = true;
    }];
    TestWebKitAPI::Util::run(&doneGettingAvailableIdentifiers);
    
    __block bool doneCompiling = false;
    [store compileContentRuleListForIdentifier:identifier encodedContentRuleList:basicFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);
        doneCompiling = true;
    }];
    TestWebKitAPI::Util::run(&doneCompiling);

    doneGettingAvailableIdentifiers = false;
    [store getAvailableContentRuleListIdentifiers:^(NSArray<NSString *> *identifiers) {
        EXPECT_NOT_NULL(identifiers);
        EXPECT_EQ(identifiers.count, 1u);
        EXPECT_STREQ(identifiers[0].UTF8String, "TestRuleList");
        doneGettingAvailableIdentifiers = true;
    }];
    TestWebKitAPI::Util::run(&doneGettingAvailableIdentifiers);

    NSData *data = [NSData dataWithContentsOfURL:[tempDir URLByAppendingPathComponent:fileName]];
    EXPECT_NOT_NULL(data);
    EXPECT_EQ(data.length, 241u);
    
    __block bool doneCheckingSource = false;
    [store _getContentRuleListSourceForIdentifier:identifier completionHandler:^(NSString *source) {
        EXPECT_NOT_NULL(source);
        EXPECT_STREQ(basicFilter.UTF8String, source.UTF8String);
        doneCheckingSource = true;
    }];
    TestWebKitAPI::Util::run(&doneCheckingSource);
    
    __block bool doneRemoving = false;
    [store removeContentRuleListForIdentifier:identifier completionHandler:^(NSError *error) {
        EXPECT_NULL(error);
        doneRemoving = true;
    }];
    TestWebKitAPI::Util::run(&doneRemoving);

    NSData *dataAfterRemoving = [NSData dataWithContentsOfURL:[tempDir URLByAppendingPathComponent:fileName]];
    EXPECT_NULL(dataAfterRemoving);
}

TEST_F(WKContentRuleListStoreTest, MultipleRuleLists)
{
    __block bool done = false;
    [testRuleListStore() compileContentRuleListForIdentifier:@"FirstRuleList" encodedContentRuleList:basicFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);
        [testRuleListStore() compileContentRuleListForIdentifier:@"SecondRuleList" encodedContentRuleList:basicFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
            EXPECT_NOT_NULL(filter);
            EXPECT_NULL(error);
            [testRuleListStore() getAvailableContentRuleListIdentifiers:^(NSArray<NSString *> *identifiers) {
                EXPECT_NOT_NULL(identifiers);
                EXPECT_EQ(identifiers.count, 2u);
                EXPECT_STREQ(identifiers[0].UTF8String, "FirstRuleList");
                EXPECT_STREQ(identifiers[1].UTF8String, "SecondRuleList");
                done = true;
            }];
        }];
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST_F(WKContentRuleListStoreTest, NonASCIISource)
{
    static NSString *nonASCIIFilter = @"[{\"action\":{\"type\":\"block\"},\"trigger\":{\"url-filter\":\".*webkit.org\"}, \"unused\":\"ðŸ’©\"}]";
    NSURL *tempDir = [testStoreURL() URLByAppendingPathComponent:@"NonASCIISource" isDirectory:YES];
    WKContentRuleListStore *store = [WKContentRuleListStore storeWithURL:tempDir];
    NSString *identifier = @"TestRuleList";
    NSString *fileName = @"ContentRuleList-TestRuleList";
    
    __block bool done = false;
    [store compileContentRuleListForIdentifier:identifier encodedContentRuleList:nonASCIIFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);

        [store _getContentRuleListSourceForIdentifier:identifier completionHandler:^(NSString *source) {
            EXPECT_NOT_NULL(source);
            EXPECT_STREQ(nonASCIIFilter.UTF8String, source.UTF8String);

            [store _removeAllContentRuleLists];
            NSData *dataAfterRemoving = [NSData dataWithContentsOfURL:[tempDir URLByAppendingPathComponent:fileName]];
            EXPECT_NULL(dataAfterRemoving);

            done = true;
        }];
    }];
    TestWebKitAPI::Util::run(&done);
}

static size_t contentExtensionAlertCount { 0 };
static bool contentExtensionReceivedAlert { false };

@interface ContentRuleListDelegate : NSObject <WKUIDelegate>
@end

@implementation ContentRuleListDelegate

- (void)webView:(WKWebView *)webView runJavaScriptAlertPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(void))completionHandler
{
    switch (contentExtensionAlertCount++) {
    case 0:
        // Default behavior.
        EXPECT_STREQ("content blockers enabled", message.UTF8String);
        break;
    case 1:
        // After having removed the content RuleList.
        EXPECT_STREQ("content blockers disabled", message.UTF8String);
        break;
    default:
        EXPECT_TRUE(false);
    }
    contentExtensionReceivedAlert = true;
    completionHandler();
}

@end

TEST_F(WKContentRuleListStoreTest, AddRemove)
{
    [testRuleListStore() _removeAllContentRuleLists];

    __block bool doneCompiling = false;
    NSString* contentBlocker = @"[{\"action\":{\"type\":\"css-display-none\",\"selector\":\".hidden\"},\"trigger\":{\"url-filter\":\".*\"}}]";
    __block RetainPtr<WKContentRuleList> ruleList;
    [testRuleListStore() compileContentRuleListForIdentifier:@"TestAddRemove" encodedContentRuleList:contentBlocker completionHandler:^(WKContentRuleList *compiledRuleList, NSError *error) {
        EXPECT_TRUE(error == nil);
        ruleList = compiledRuleList;
        doneCompiling = true;
    }];
    TestWebKitAPI::Util::run(&doneCompiling);
    EXPECT_NOT_NULL(ruleList);

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration userContentController] addContentRuleList:ruleList.get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr delegate = adoptNS([[ContentRuleListDelegate alloc] init]);
    [webView setUIDelegate:delegate.get()];

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"contentBlockerCheck" withExtension:@"html"]];
    contentExtensionAlertCount = 0;
    contentExtensionReceivedAlert = false;
    [webView loadRequest:request];
    TestWebKitAPI::Util::run(&contentExtensionReceivedAlert);

    [[configuration userContentController] removeContentRuleList:ruleList.get()];

    contentExtensionReceivedAlert = false;
    [webView reload];
    TestWebKitAPI::Util::run(&contentExtensionReceivedAlert);
}

#if PLATFORM(IOS_FAMILY)
TEST_F(WKContentRuleListStoreTest, UnsafeMMap)
{
    RetainPtr<NSString> tempDir = [testStoreURL() URLByAppendingPathComponent:@"UnsafeMMapTest" isDirectory:YES].path;
    RetainPtr<WKContentRuleListStore> store = [WKContentRuleListStore storeWithURL:[NSURL fileURLWithPath:tempDir.get() isDirectory:YES]];
    static NSString *compiledIdentifier = @"CompiledRuleList";
    static NSString *copiedIdentifier = @"CopiedRuleList";
    static NSString *ruleListSourceString = @"[{\"action\":{\"type\":\"block\"},\"trigger\":{\"url-filter\":\"blockedsubresource\"}}]";
    RetainPtr<NSString> compiledFilePath = [tempDir stringByAppendingPathComponent:@"ContentRuleList-CompiledRuleList"];
    RetainPtr<NSString> copiedFilePath = [tempDir stringByAppendingPathComponent:@"ContentRuleList-CopiedRuleList"];

    __block bool doneCompiling = false;
    [store compileContentRuleListForIdentifier:compiledIdentifier encodedContentRuleList:ruleListSourceString completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);
        doneCompiling = true;
    }];
    TestWebKitAPI::Util::run(&doneCompiling);

    auto hasCompleteProtection = [] (const RetainPtr<NSString>& path) {
        NSError *error = nil;
        NSDictionary<NSFileAttributeKey, id> *attributes = [[NSFileManager defaultManager] attributesOfItemAtPath:path.get() error:&error];
        EXPECT_NULL(error);
        return [[attributes objectForKey:NSFileProtectionKey] isEqualToString:NSFileProtectionComplete];
    };
    
    NSError *error = nil;
    [[NSFileManager defaultManager] copyItemAtPath:compiledFilePath.get() toPath:copiedFilePath.get() error:&error];
    EXPECT_NULL(error);
    EXPECT_FALSE(hasCompleteProtection(copiedFilePath));
    [[NSFileManager defaultManager] setAttributes:@{ NSFileProtectionKey: NSFileProtectionComplete } ofItemAtPath:copiedFilePath.get() error:&error];
    EXPECT_NULL(error);
#if !PLATFORM(IOS_FAMILY_SIMULATOR)
    EXPECT_TRUE(hasCompleteProtection(copiedFilePath));
#endif

    __block bool doneLookingUp = false;
    [store lookUpContentRuleListForIdentifier:copiedIdentifier completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);
        doneLookingUp = true;
    }];
    TestWebKitAPI::Util::run(&doneLookingUp);
    EXPECT_FALSE(hasCompleteProtection(copiedFilePath));
    
    __block bool doneRemoving = false;
    [store removeContentRuleListForIdentifier:compiledIdentifier completionHandler:^(NSError *error) {
        EXPECT_NULL(error);
        [store removeContentRuleListForIdentifier:copiedIdentifier completionHandler:^(NSError *error) {
            EXPECT_NULL(error);
            doneRemoving = true;
        }];
    }];
    TestWebKitAPI::Util::run(&doneRemoving);
}
#endif // PLATFORM(IOS_FAMILY)

static RetainPtr<WKContentRuleList> compileContentRuleList(const char* json, NSString *identifier = @"testidentifier")
{
    if ([identifier isEqualToString:@"testidentifier"])
        [testRuleListStore() _removeAllContentRuleLists];

    __block RetainPtr<WKContentRuleList> list;
    [testRuleListStore() compileContentRuleListForIdentifier:identifier encodedContentRuleList:[NSString stringWithFormat:@"%s", json] completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NULL(error);
        list = filter;
    }];
    while (!list)
        TestWebKitAPI::Util::spinRunLoop();

    return list;
}

static RetainPtr<TestNavigationDelegate> navigationDelegateAllowingActiveActionsOnTestHost()
{
    static RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences._activeContentRuleListActionPatterns = @{
            @"testidentifier": [NSSet setWithObject:@"testscheme://testhost/*"],
            @"testidentifier2": [NSSet setWithObject:@"testscheme://testhost/*"],
        };
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    return delegate;
}

static void checkURLs(const Vector<String>& actual, const Vector<String>& expected)
{
    EXPECT_EQ(actual.size(), expected.size());
    for (size_t i = 0; i < std::min(actual.size(), expected.size()); i++)
        EXPECT_WK_STREQ(actual[i], expected[i]);
}

TEST_F(WKContentRuleListStoreTest, ModifyHeaders)
{
    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "modify-headers", "priority": 2, "request-headers": [ {
                "operation": "set",
                "header": "testkey",
                "value": "testvalue"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 3, "request-headers": [ {
                "operation": "remove",
                "header": "Accept"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 4, "request-headers": [ {
                "operation": "append",
                "header": "Content-Type",
                "value": "Modified-by-test"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        } ]
    )JSON");

    __block bool receivedAllRequests { false };
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id <WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        NSDictionary<NSString *, NSString *> *fields = [task.request allHTTPHeaderFields];
        if ([path isEqualToString:@"/main.html"]) {
            EXPECT_WK_STREQ(fields[@"Content-Type"], "Modified-by-test");
            EXPECT_WK_STREQ(fields[@"testkey"], "testvalue");
            EXPECT_NULL(fields[@"Accept"]);
            return respond(task, "<iframe src='//otherhost/frame.html'></iframe>");
        }
        if ([path isEqualToString:@"/frame.html"]) {
            EXPECT_NULL(fields[@"Content-Type"]);
            EXPECT_NULL(fields[@"testkey"]);
            EXPECT_NOT_NULL(fields[@"Accept"]);
            return respond(task, "<script>fetch('//testhost/fetch.txt',{headers: {'Content-Type': 'application/json'}})</script>");
        }
        if ([path isEqualToString:@"/fetch.txt"]) {
            EXPECT_WK_STREQ(fields[@"Content-Type"], "application/json; Modified-by-test");
            EXPECT_WK_STREQ(fields[@"testkey"], "testvalue");
            EXPECT_NULL(fields[@"Accept"]);
            receivedAllRequests = true;
            return respond(task, "");
        }
        ASSERT_NOT_REACHED();
    };

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [[configuration userContentController] addContentRuleList:list.get()];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"testscheme"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration.get()]);
    RetainPtr delegate = navigationDelegateAllowingActiveActionsOnTestHost();
    webView.get().navigationDelegate = delegate.get();
    __block bool receivedActionNotification { false };
    __block Vector<String> urls;
    delegate.get().contentRuleListPerformedAction = ^(WKWebView *, NSString *identifier, _WKContentRuleListAction *action, NSURL *url) {
        urls.append(url.absoluteString);
        EXPECT_TRUE(action.modifiedHeaders);
        receivedActionNotification = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"testscheme://testhost/main.html"]]];
    TestWebKitAPI::Util::run(&receivedAllRequests);
    TestWebKitAPI::Util::run(&receivedActionNotification);
    checkURLs(urls, {
        "testscheme://testhost/main.html"_s,
        "testscheme://testhost/fetch.txt"_s
    });
    
    // FIXME: Appending to the User-Agent replaces the user agent because we haven't added the user agent yet when processing the request.
}

TEST_F(WKContentRuleListStoreTest, ModifyHeadersWithCompetingRulesWhereAppendWins)
{
    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "modify-headers", "priority": 4, "request-headers": [ {
                "operation": "append",
                "header": "test-header-1",
                "value": "test-value-1"
            }, {
                "operation": "append",
                "header": "test-header-2",
                "value": "test-value-2"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 3, "request-headers": [ {
                "operation": "set",
                "header": "test-header-1",
                "value": "should-not-apply"
            }, {
                "operation": "set",
                "header": "test-header-2",
                "value": "should-not-apply"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 2, "request-headers": [ {
                "operation": "remove",
                "header": "test-header-1"
            }, {
                "operation": "remove",
                "header": "test-header-2"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 1, "request-headers": [ {
                "operation": "append",
                "header": "test-header-1",
                "value": "other-test-value-1"
            }, {
                "operation": "append",
                "header": "test-header-2",
                "value": "other-test-value-2"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }]
    )JSON");

    __block bool receivedAllRequests { false };
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id <WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        NSDictionary<NSString *, NSString *> *fields = [task.request allHTTPHeaderFields];
        if ([path isEqualToString:@"/main.html"]) {
            EXPECT_WK_STREQ(fields[@"test-header-1"], "test-value-1; other-test-value-1");
            EXPECT_WK_STREQ(fields[@"test-header-2"], "test-value-2; other-test-value-2");
            receivedAllRequests = true;
            return respond(task, "");
        }
        ASSERT_NOT_REACHED();
    };

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [[configuration userContentController] addContentRuleList:list.get()];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"testscheme"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration.get()]);
    RetainPtr delegate = navigationDelegateAllowingActiveActionsOnTestHost();
    webView.get().navigationDelegate = delegate.get();
    __block bool receivedActionNotification { false };
    __block Vector<String> urls;
    delegate.get().contentRuleListPerformedAction = ^(WKWebView *, NSString *identifier, _WKContentRuleListAction *action, NSURL *url) {
        urls.append(url.absoluteString);
        EXPECT_TRUE(action.modifiedHeaders);
        receivedActionNotification = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"testscheme://testhost/main.html"]]];
    TestWebKitAPI::Util::run(&receivedAllRequests);
    TestWebKitAPI::Util::run(&receivedActionNotification);
    checkURLs(urls, {
        "testscheme://testhost/main.html"_s,
    });
}

TEST_F(WKContentRuleListStoreTest, ModifyHeadersWithCompetingRulesWhereSetWins)
{
    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "modify-headers", "priority": 10, "request-headers": [ {
                "operation": "append",
                "header": "test-header",
                "value": "second-test-value"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 20, "request-headers": [ {
                "operation": "set",
                "header": "test-header",
                "value": "should-not-apply"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 40, "request-headers": [ {
                "operation": "remove",
                "header": "test-header"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 80, "request-headers": [ {
                "operation": "set",
                "header": "test-header",
                "value": "test-value"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 3, "request-headers": [ {
                "operation": "set",
                "header": "other-header",
                "value": "a"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 2, "request-headers": [ {
                "operation": "append",
                "header": "other-header",
                "value": "b"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 1, "request-headers": [ {
                "operation": "append",
                "header": "other-header",
                "value": "c"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }]
    )JSON");

    __block bool receivedAllRequests { false };
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id <WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        NSDictionary<NSString *, NSString *> *fields = [task.request allHTTPHeaderFields];
        if ([path isEqualToString:@"/main.html"]) {
            EXPECT_WK_STREQ(fields[@"test-header"], "test-value; second-test-value");
            EXPECT_WK_STREQ(fields[@"other-header"], "a; b; c");
            receivedAllRequests = true;
            return respond(task, "");
        }
        ASSERT_NOT_REACHED();
    };

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [[configuration userContentController] addContentRuleList:list.get()];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"testscheme"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration.get()]);
    RetainPtr delegate = navigationDelegateAllowingActiveActionsOnTestHost();
    webView.get().navigationDelegate = delegate.get();
    __block bool receivedActionNotification { false };
    __block Vector<String> urls;
    delegate.get().contentRuleListPerformedAction = ^(WKWebView *, NSString *identifier, _WKContentRuleListAction *action, NSURL *url) {
        urls.append(url.absoluteString);
        EXPECT_TRUE(action.modifiedHeaders);
        receivedActionNotification = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"testscheme://testhost/main.html"]]];
    TestWebKitAPI::Util::run(&receivedAllRequests);
    TestWebKitAPI::Util::run(&receivedActionNotification);
    checkURLs(urls, {
        "testscheme://testhost/main.html"_s,
    });
}

TEST_F(WKContentRuleListStoreTest, ModifyHeadersWithCompetingRulesWhereRemoveWins)
{
    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "modify-headers", "priority": 5, "request-headers": [ {
                "operation": "append",
                "header": "test-header",
                "value": "second-should-not-apply"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 7, "request-headers": [ {
                "operation": "set",
                "header": "test-header",
                "value": "should-not-apply"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 9, "request-headers": [ {
                "operation": "remove",
                "header": "test-header"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 3, "request-headers": [ {
                "operation": "remove",
                "header": "test-header"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }]
    )JSON");

    __block bool receivedAllRequests { false };
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id <WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        NSDictionary<NSString *, NSString *> *fields = [task.request allHTTPHeaderFields];
        if ([path isEqualToString:@"/main.html"]) {
            EXPECT_WK_STREQ(fields[@"test-header"], "");
            receivedAllRequests = true;
            return respond(task, "");
        }
        ASSERT_NOT_REACHED();
    };

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [[configuration userContentController] addContentRuleList:list.get()];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"testscheme"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration.get()]);
    RetainPtr delegate = navigationDelegateAllowingActiveActionsOnTestHost();
    webView.get().navigationDelegate = delegate.get();
    __block bool receivedActionNotification { false };
    __block Vector<String> urls;
    delegate.get().contentRuleListPerformedAction = ^(WKWebView *, NSString *identifier, _WKContentRuleListAction *action, NSURL *url) {
        urls.append(url.absoluteString);
        EXPECT_TRUE(action.modifiedHeaders);
        receivedActionNotification = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"testscheme://testhost/main.html"]]];
    TestWebKitAPI::Util::run(&receivedAllRequests);
    TestWebKitAPI::Util::run(&receivedActionNotification);
    checkURLs(urls, {
        "testscheme://testhost/main.html"_s,
    });
}

TEST_F(WKContentRuleListStoreTest, ModifyHeadersWithMultipleRuleLists)
{
    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "modify-headers", "priority": 4, "request-headers": [ {
                "operation": "append",
                "header": "test-header",
                "value": "b"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 8, "request-headers": [ {
                "operation": "set",
                "header": "test-header",
                "value": "a"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        } ]
    )JSON", @"testidentifier");

    auto secondList = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "modify-headers", "priority": 1, "request-headers": [ {
                "operation": "append",
                "header": "test-header",
                "value": "c"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }, {
            "action": { "type": "modify-headers", "priority": 2, "request-headers": [ {
                "operation": "remove",
                "header": "test-header"
            } ] },
            "trigger": { "url-filter": "testscheme" }
        }]
    )JSON", @"testidentifier2");

    __block bool receivedAllRequests { false };
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id <WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        NSDictionary<NSString *, NSString *> *fields = [task.request allHTTPHeaderFields];
        if ([path isEqualToString:@"/main.html"]) {
            EXPECT_WK_STREQ(fields[@"test-header"], "a; b; c");
            receivedAllRequests = true;
            return respond(task, "");
        }
        ASSERT_NOT_REACHED();
    };

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [[configuration userContentController] addContentRuleList:list.get()];
    [[configuration userContentController] addContentRuleList:secondList.get()];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"testscheme"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration.get()]);
    RetainPtr delegate = navigationDelegateAllowingActiveActionsOnTestHost();
    webView.get().navigationDelegate = delegate.get();
    __block bool receivedActionNotification { false };
    __block Vector<String> urls;
    delegate.get().contentRuleListPerformedAction = ^(WKWebView *, NSString *identifier, _WKContentRuleListAction *action, NSURL *url) {
        urls.append(url.absoluteString);
        EXPECT_TRUE(action.modifiedHeaders);
        receivedActionNotification = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"testscheme://testhost/main.html"]]];
    TestWebKitAPI::Util::run(&receivedAllRequests);
    TestWebKitAPI::Util::run(&receivedActionNotification);
    checkURLs(urls, {
        "testscheme://testhost/main.html"_s,
        "testscheme://testhost/main.html"_s,
    });
}

TEST_F(WKContentRuleListStoreTest, Redirect)
{
    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "redirect", "redirect": {
                "url": "othertestscheme://not-testhost/1-redirected.txt"
            } },
            "trigger": { "url-filter": "1.txt" }
        }, {
            "action": { "type": "redirect", "redirect": { "transform": {
                "port": "123",
                "ignored-comment": "123 is a forbidden port, so this URL is not seen by the WKURLSchemeHandler."
            } } },
            "trigger": { "url-filter": "2.txt" }
        }, {
            "action": { "type": "redirect", "redirect": { "transform": {
                "host": "newhost",
                "username": "newusername",
                "port": "443"
            } } },
            "trigger": { "url-filter": "3.txt" }
        }, {
            "action": { "type": "redirect", "redirect": { "transform": {
                "port": "",
                "scheme": "othertestscheme",
                "query": "?key=value"
            } } },
            "trigger": { "url-filter": "4.txt" }
        }, {
            "action": { "type": "redirect", "redirect": { "transform": {
                "password": "testpassword",
                "query": "",
                "fragment": "#fragment-to-be-added"
            } } },
            "trigger": { "url-filter": "5.txt" }
        }, {
            "action": { "type": "redirect", "redirect": { "transform": {
                "password": "testpassword",
                "fragment": ""
            } } },
            "trigger": { "url-filter": "6.txt" }
        }, {
            "action": { "type": "redirect", "redirect": { "transform": {
                "query": "?",
                "fragment": "#"
            } } },
            "trigger": { "url-filter": "7.txt" }
        }, {
            "action": { "type": "redirect", "redirect": { "transform": {
                "query-transform": {
                    "remove-parameters": [ "parameter-to-remove" ],
                    "add-or-replace-parameters": [
                        { "key": "key-to-add", "value": "value-to-add" },
                        { "key": "key-to-replace-only", "value": "value-to-replace-only", "replace-only": true },
                        { "key": "key-to-replace-only-but-not-found", "value": "value-to-replace-only-but-not-found", "replace-only": true }
                    ]
                }
            } } },
            "trigger": { "url-filter": "8.txt" }
        }, {
            "action": { "type": "redirect", "redirect": { "regex-substitution": "testscheme://replaced-by-regex/\\1.txt" } },
            "trigger": { "url-filter": "(9).txt" }
        } ]
    )JSON");

    __block bool receivedAllRequests { false };
    __block RetainPtr urls = adoptNS([NSMutableArray new]);
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id <WKURLSchemeTask> task) {
        NSURL *url = task.request.URL;
        [urls addObject:url];
        NSString *path = url.path;
        if ([path isEqualToString:@"/main.html"]) {
            return respond(task, R"HTML(
                <script>
                    async function fetchSubresources()
                    {
                        try { await fetch('1.txt') } catch(e) { };
                        try { await fetch('//not-testhost-should-not-trigger-action/2.txt', {mode:'no-cors'}) } catch(e) { };
                        try { await fetch('//testhost/2.txt') } catch(e) { };
                        try { await fetch('/3.txt?query-should-not-be-removed') } catch(e) { };
                        try { await fetch('//testhost:80/4.txt#fragment-should-not-be-removed') } catch(e) { };
                        try { await fetch('5.txt?query-should-be-removed') } catch(e) { };
                        try { await fetch('6.txt#fragment-should-be-removed') } catch(e) { };
                        try { await fetch('7.txt') } catch(e) { };
                        try { await fetch('8.txt?key-to-replace-only=pre-replacement-value') } catch(e) { };
                        try { await fetch('9.txt') } catch(e) { };
                    }
                    fetchSubresources();
                </script>
            )HTML");
        }
        if ([path isEqualToString:@"/9.txt"])
            receivedAllRequests = true;
        respond(task, "");
    };

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [[configuration userContentController] addContentRuleList:list.get()];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"testscheme"];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"othertestscheme"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration.get()]);
    RetainPtr delegate = navigationDelegateAllowingActiveActionsOnTestHost();
    webView.get().navigationDelegate = delegate.get();
    __block bool receivedActionNotification { false };
    __block Vector<String> urlsFromCallback;
    delegate.get().contentRuleListPerformedAction = ^(WKWebView *, NSString *identifier, _WKContentRuleListAction *action, NSURL *url) {
        urlsFromCallback.append(url.absoluteString);
        EXPECT_TRUE(action.redirected);
        receivedActionNotification = true;
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"testscheme://testhost/main.html"]]];
    TestWebKitAPI::Util::run(&receivedAllRequests);
    TestWebKitAPI::Util::run(&receivedActionNotification);

    Vector<String> expectedRequestedURLs {
        "testscheme://testhost/main.html"_s,
        "othertestscheme://not-testhost/1-redirected.txt"_s,
        "testscheme://not-testhost-should-not-trigger-action/2.txt"_s,
        "testscheme://newusername@newhost:443/3.txt?query-should-not-be-removed"_s,
        "othertestscheme://testhost/4.txt?key=value#fragment-should-not-be-removed"_s,
        "testscheme://:testpassword@testhost/5.txt#fragment-to-be-added"_s,
        "testscheme://:testpassword@testhost/6.txt"_s,
        "testscheme://testhost/7.txt?#"_s,
        "testscheme://testhost/8.txt?key-to-replace-only=value-to-replace-only&key-to-add=value-to-add"_s,
        "testscheme://replaced-by-regex/9.txt"_s,
    };
    EXPECT_EQ(expectedRequestedURLs.size(), [urls count]);
    for (size_t i = 0; i < expectedRequestedURLs.size(); i++)
        EXPECT_WK_STREQ(expectedRequestedURLs[i], [[urls objectAtIndex:i] absoluteString]);

    expectedRequestedURLs.removeAt(0);
    expectedRequestedURLs[1] = "testscheme://testhost:123/2.txt"_s;
    checkURLs(urlsFromCallback, expectedRequestedURLs);
}

TEST_F(WKContentRuleListStoreTest, MainResourceCrossOriginRedirect)
{
    using namespace TestWebKitAPI;
    HTTPServer server({
        { "/1.txt"_s, { "<script>alert('this should never load')</script>"_s } },
        { "/1.replaced"_s, { "<script>document.cookie = 'key=value'; alert('loaded replacement successfully: ' + document.cookie)</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "redirect", "redirect": { "regex-substitution": "https://webkit.org/\\1.replaced" } },
            "trigger": { "url-filter": "(1).txt" }
        } ]
    )JSON");

    auto configuration = server.httpsProxyConfiguration();
    [[configuration userContentController] addContentRuleList:list.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration]);

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences._activeContentRuleListActionPatterns = @{
            @"testidentifier": [NSSet setWithObject:@"https://example.com/*"]
        };
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    [delegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = delegate.get();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/1.txt"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded replacement successfully: key=value");
}

TEST_F(WKContentRuleListStoreTest, MainResourceSameOriginRedirect)
{
    using namespace TestWebKitAPI;

    HTTPServer server({
        { "/redirect?"_s, { "<script>addEventListener('pageshow', () => { alert('redirected successfully') });</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "redirect", "redirect": { "transform": { "query-transform": { "remove-parameters": [ "ved" ] } } } },
            "trigger": { "url-filter": "redirect" }
        } ]
    )JSON");

    auto configuration = server.httpsProxyConfiguration();
    [configuration.userContentController addContentRuleList:list.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration]);

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences._activeContentRuleListActionPatterns = @{
            @"testidentifier": [NSSet setWithObject:@"https://example.com/*"]
        };
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    [delegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = delegate.get();

    auto originalURL = [NSURL URLWithString:@"https://example.com/redirect?ved=123"];
    [webView loadRequest:[NSURLRequest requestWithURL:originalURL]];

    // Verify that the parameters were removed from the URL and the page loads.
    EXPECT_WK_STREQ([webView _test_waitForAlert], "redirected successfully");
}

TEST_F(WKContentRuleListStoreTest, MainResourceCrossOriginRedirectFromLoadedPageWithoutActivePatterns)
{
    using namespace TestWebKitAPI;
    HTTPServer server({
        { "/example"_s, { "<script>addEventListener('pageshow', () => { alert('original page loaded') });</script>"_s } },
        { "/after_redirect"_s, { "<script>alert('loaded replacement successfully: ' + window.location.href)</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "redirect", "redirect": { "regex-substitution": "https://apple.com/after_redirect" } },
            "trigger": { "url-filter": "before_redirect" }
        } ]
    )JSON");

    auto configuration = server.httpsProxyConfiguration();
    [[configuration userContentController] addContentRuleList:list.get()];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration]);

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences._activeContentRuleListActionPatterns = @{
            @"testidentifier": [NSSet setWithObject:@"https://webkit.org/*"]
        };
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    [delegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = delegate.get();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "original page loaded");
    [webView evaluateJavaScript:@"window.location = 'https://webkit.org/before_redirect'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded replacement successfully: https://apple.com/after_redirect");
    [webView goBack];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "original page loaded");
}

TEST_F(WKContentRuleListStoreTest, MainResourceCrossOriginRedirectWhenRestoringFromBackForwardCache)
{
    using namespace TestWebKitAPI;
    HTTPServer server({
        { "/first"_s, { "<script>addEventListener('pageshow', event => window.wasPersisted = event.persisted)</script>"_s } },
        { "/second"_s, { "second"_s } },
        { "/after_redirect"_s, { "after redirect"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "redirect", "redirect": { "regex-substitution": "https://apple.com/after_redirect" } },
            "trigger": { "url-filter": "before_redirect" }
        } ]
    )JSON");

    auto configuration = server.httpsProxyConfiguration();
    [[configuration userContentController] addContentRuleList:list.get()];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSZeroRect configuration:configuration]);

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences._activeContentRuleListActionPatterns = @{
            @"testidentifier": [NSSet setWithObject:@"https://webkit.org/*"]
        };
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    [delegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = delegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/first"]]];
    [delegate waitForDidFinishNavigation];

    [webView objectByEvaluatingJavaScript:@"history.replaceState(null, '', '/before_redirect'); true"];
    EXPECT_WK_STREQ("https://webkit.org/before_redirect", [webView URL].absoluteString);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/second"]]];
    [delegate waitForDidFinishNavigation];

    __block bool didFinishNavigation = false;
    __block bool didTerminateWebProcess = false;
    __block bool done = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        didFinishNavigation = true;
        done = true;
    };
    delegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        didTerminateWebProcess = true;
        done = true;
    };

    [webView goBack];
    Util::run(&done);

    ASSERT_FALSE(didTerminateWebProcess);
    EXPECT_TRUE(didFinishNavigation);
    EXPECT_WK_STREQ("https://webkit.org/before_redirect", [webView URL].absoluteString);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.wasPersisted"] boolValue]);
}

// Loads https://example.net/start, which the server redirects to a URL that the rule list redirects to another site, and
// returns the alert of the page that loads. A web process that is terminated never shows one.
static RetainPtr<NSString> loadThroughServerRedirectToRuleRedirect(bool (^permitsRedirectAtURL)(NSURL *), NSURL *previousURL = nil, const char* substitution = "https://webkit.org/after_redirect", NSMutableArray<NSString *> *decidedURLs = nil, bool keepsWebProcess = false)
{
    using namespace TestWebKitAPI;
    HTTPServer server({
        { "/previous"_s, { "<script>alert('previous page loaded')</script>"_s } },
        { "/start"_s, { 301, { { "Location"_s, "https://example.com/before_redirect"_s } } } },
        { "/before_redirect"_s, { "<script>alert(location.href)</script>"_s } },
        { "/after_redirect"_s, { "<script>document.cookie = 'key=value'; alert(`${location.href} ${document.cookie}`)</script>"_s } },
        { "/after_redirect?from=https://example.com/before_redirect"_s, { "<script>document.cookie = 'key=value'; alert(`${location.href} ${document.cookie}`)</script>"_s } },
        { "/after_redirect?from=https://webkit.org/after_redirect?from=https://example.com/before_redirect"_s, { "<script>alert(`applied twice: ${location.href}`)</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSString *rules = [NSString stringWithFormat:@"[ { \"action\": { \"type\": \"redirect\", \"redirect\": { \"regex-substitution\": \"%s\" } }, \"trigger\": { \"url-filter\": \".*before_redirect.*\" } } ]", substitution];
    auto list = compileContentRuleList(rules.UTF8String);

    auto configuration = server.httpsProxyConfiguration();
    [[configuration userContentController] addContentRuleList:list.get()];
    if (keepsWebProcess) {
        setFeatureEnabled(configuration, @"SiteIsolationEnabled", false);

        RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
        processPoolConfiguration.get().processSwapsOnNavigation = NO;
        configuration.processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]).get();
    }

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration]);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        [decidedURLs addObject:action.request.URL.absoluteString];
        if (permitsRedirectAtURL(action.request.URL))
            preferences._activeContentRuleListActionPatterns = @{ @"testidentifier": [NSSet setWithObject:@"https://*/*"] };

        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    __block RetainPtr<NSString> result;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        result = @"web process terminated";
    };

    navigationDelegate.get().didFailProvisionalNavigation = ^(WKWebView *, WKNavigation *, NSError *error) {
        result = [NSString stringWithFormat:@"navigation failed: %@", error.localizedDescription];
    };

    navigationDelegate.get().didCommitNavigation = ^(WKWebView *view, WKNavigation *) {
        if ([view.URL.absoluteString isEqualToString:@"about:blank"])
            result = @"committed about:blank";
    };

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().runJavaScriptAlertPanelWithMessage = ^(WKWebView *, NSString *message, WKFrameInfo *, void (^completionHandler)(void)) {
        result = message;
        completionHandler();
    };

    webView.get().UIDelegate = uiDelegate.get();

    auto loadAndWaitForResult = ^(NSURL *url) {
        result = nil;
        [webView loadRequest:[NSURLRequest requestWithURL:url]];
        while (!result)
            Util::spinRunLoop();
    };

    if (previousURL)
        loadAndWaitForResult(previousURL);

    loadAndWaitForResult([NSURL URLWithString:@"https://example.net/start"]);
    return result;
}

TEST_F(WKContentRuleListStoreTest, MainResourceCrossOriginRedirectAfterServerRedirect)
{
    RetainPtr result = loadThroughServerRedirectToRuleRedirect(^bool(NSURL *) {
        return true;
    });
    EXPECT_WK_STREQ(result.get(), "https://webkit.org/after_redirect key=value");
}

TEST_F(WKContentRuleListStoreTest, MainResourceCrossOriginRedirectPermittedAtServerRedirect)
{
    RetainPtr result = loadThroughServerRedirectToRuleRedirect(^bool(NSURL *url) {
        return [url.path isEqualToString:@"/before_redirect"];
    });
    EXPECT_WK_STREQ(result.get(), "https://webkit.org/after_redirect key=value");
}

TEST_F(WKContentRuleListStoreTest, MainResourceCrossOriginRedirectAfterServerRedirectFromAnotherSite)
{
    RetainPtr result = loadThroughServerRedirectToRuleRedirect(^bool(NSURL *) {
        return true;
    }, [NSURL URLWithString:@"https://example.org/previous"]);
    EXPECT_WK_STREQ(result.get(), "https://webkit.org/after_redirect key=value");
}

TEST_F(WKContentRuleListStoreTest, MainResourceCrossOriginRedirectAfterServerRedirectAppliesOnce)
{
    // The redirect target still matches the url-filter, so applying the rule a second time would wrap it again.
    RetainPtr result = loadThroughServerRedirectToRuleRedirect(^bool(NSURL *) {
        return true;
    }, nil, "https://webkit.org/after_redirect?from=\\\\0");
    EXPECT_WK_STREQ(result.get(), "https://webkit.org/after_redirect?from=https://example.com/before_redirect key=value");
}

TEST_F(WKContentRuleListStoreTest, MainResourceCrossOriginRedirectAfterServerRedirectAsksClientOnce)
{
    // The redirect stays in the web process that showed the previous page.
    RetainPtr decidedURLs = adoptNS([NSMutableArray new]);
    RetainPtr result = loadThroughServerRedirectToRuleRedirect(^bool(NSURL *) {
        return true;
    }, [NSURL URLWithString:@"https://example.net/previous"], "https://webkit.org/after_redirect", decidedURLs.get(), true);
    EXPECT_WK_STREQ(result.get(), "https://webkit.org/after_redirect key=value");
    NSArray *expectedURLs = @[ @"https://example.net/previous", @"https://example.net/start", @"https://webkit.org/after_redirect" ];
    EXPECT_WK_STREQ([decidedURLs componentsJoinedByString:@", "], [expectedURLs componentsJoinedByString:@", "]);
}

TEST_F(WKContentRuleListStoreTest, MainResourceServerRedirectWithoutActivePatterns)
{
    RetainPtr result = loadThroughServerRedirectToRuleRedirect(^bool(NSURL *) {
        return false;
    });
    EXPECT_WK_STREQ(result.get(), "https://example.com/before_redirect");
}

TEST_F(WKContentRuleListStoreTest, NullPatternSet)
{
    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "redirect", "redirect": {
                "url": "testscheme://testhost/main-redirected.html"
            } },
            "trigger": { "url-filter": "main.html" }
        } ]
    )JSON");

    __block std::optional<bool> redirectedResult;
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id <WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        if ([path isEqualToString:@"/main.html"])
            redirectedResult = false;
        else {
            EXPECT_WK_STREQ(path, "/main-redirected.html");
            redirectedResult = true;
        }
        respond(task, "");
    };

    __block enum class DelegateAction : uint8_t {
        AllowAll,
        AllowNone,
        AllowTestHost,
    } delegateAction;
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        EXPECT_NOT_NULL(preferences._activeContentRuleListActionPatterns);
        EXPECT_EQ(preferences._activeContentRuleListActionPatterns.count, 0u);
        switch (delegateAction) {
        case DelegateAction::AllowAll:
            preferences._activeContentRuleListActionPatterns = [NSDictionary dictionaryWithObject:[NSSet setWithObject:@"testscheme://*/*"] forKey:@"testidentifier"];
            break;
        case DelegateAction::AllowNone:
            preferences._activeContentRuleListActionPatterns = [NSDictionary dictionary];
            break;
        case DelegateAction::AllowTestHost:
            preferences._activeContentRuleListActionPatterns = [NSDictionary dictionaryWithObject:[NSSet setWithObject:@"testscheme://testhost/*"] forKey:@"testidentifier"];
            break;
        }
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [[configuration userContentController] addContentRuleList:list.get()];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"testscheme"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration.get()]);
    webView.get().navigationDelegate = delegate.get();

    auto getRedirectResult = ^(DelegateAction action) {
        delegateAction = action;
        redirectedResult = std::nullopt;
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"testscheme://testhost/main.html"]]];
        while (!redirectedResult)
            TestWebKitAPI::Util::spinRunLoop();
        return *redirectedResult;
    };
    EXPECT_TRUE(getRedirectResult(DelegateAction::AllowAll));
    EXPECT_FALSE(getRedirectResult(DelegateAction::AllowNone));
    EXPECT_TRUE(getRedirectResult(DelegateAction::AllowTestHost));
}

TEST_F(WKContentRuleListStoreTest, ExtensionPath)
{
    auto list = compileContentRuleList(R"JSON(
        [ {
            "action": { "type": "redirect", "redirect": {
                "extension-path": "/redirected-to-extension?no-query#no-fragment"
            } },
            "trigger": { "url-filter": "main.html" }
        } ]
    )JSON");

    __block RetainPtr<NSURL> redirectedURL;
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id <WKURLSchemeTask> task) {
        redirectedURL = task.request.URL;
        respond(task, "");
    };

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences._activeContentRuleListActionPatterns = [NSDictionary dictionaryWithObject:[NSSet setWithObject:@"testscheme://testhost/*"] forKey:@"testidentifier"];
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [[configuration userContentController] _addContentRuleList:list.get() extensionBaseURL:[NSURL URLWithString:@"extension-scheme://extension-host/"]];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"testscheme"];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"extension-scheme"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:configuration.get()]);
    webView.get().navigationDelegate = delegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"testscheme://testhost/main.html"]]];
    while (!redirectedURL)
        TestWebKitAPI::Util::spinRunLoop();
    EXPECT_WK_STREQ([redirectedURL absoluteString], "extension-scheme://extension-host/redirected-to-extension%3Fno-query%23no-fragment");
}

TEST_F(WKContentRuleListStoreTest, NonASCIIEscaped)
{
    NSString *source = @"[{\"action\":{\"type\":\"block\"},\"trigger\":{\"url-filter\":\"t,[{`\\\\\\\\\\\\20442=OvI6\",\"\":[\"\"]}}]";
    __block bool done { false };
    [testRuleListStore() compileContentRuleListForIdentifier:@"test" encodedContentRuleList:source completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NULL(filter);
        EXPECT_NOT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

static RetainPtr<NSString> createMixedContentAutoUpgradeJsonRuleList()
{
    auto* mixedContentAutoupgrade = @{
        @"trigger" : @{
            @"url-filter" : @"http://.*",
            @"if-top-url" : @[ @"https://.*" ],
            @"resource-type" : @[
                // Only upgrade image and media (i.e. audio and video) per
                // https://www.w3.org/TR/mixed-content/#upgrade-algorithm
                @"image", @"media"
            ],
        },
        @"action" : @{
            @"type" : @"make-https",
        },
    };

    RetainPtr jsonData = [NSJSONSerialization dataWithJSONObject:@[ mixedContentAutoupgrade ] options:NSJSONWritingPrettyPrinted error:nil];
    return adoptNS([[NSString alloc] initWithData:jsonData.get() encoding:NSUTF8StringEncoding]);
}

TEST_F(WKContentRuleListStoreTest, ConcurrentCompilationsSingleStore)
{
    RetainPtr string = createMixedContentAutoUpgradeJsonRuleList();
    static constexpr unsigned totalRequests = 30;
    __block unsigned finishedCount = 0;
    for (unsigned i = 0; i < totalRequests; ++i) {
        [testRuleListStore() compileContentRuleListForIdentifier:@"test" encodedContentRuleList:string.get() completionHandler:^(WKContentRuleList *filter, NSError *error) {
            EXPECT_NOT_NULL(filter);
            EXPECT_NULL(error);
            ++finishedCount;
        }];
    }
    while (finishedCount < totalRequests)
        TestWebKitAPI::Util::spinRunLoop();
}

TEST_F(WKContentRuleListStoreTest, ConcurrentCompilationsMultipleStores)
{
    static constexpr unsigned totalRequests = 30;

    Vector<RetainPtr<WKContentRuleListStore>> stores;
    RetainPtr tempDir = [testStoreURL() URLByAppendingPathComponent:@"MultipleStores" isDirectory:YES];
    for (unsigned i = 0; i < totalRequests; ++i)
        stores.append([WKContentRuleListStore storeWithURL:tempDir.get()]);

    RetainPtr string = createMixedContentAutoUpgradeJsonRuleList();
    __block unsigned finishedCount = 0;
    for (unsigned i = 0; i < totalRequests; ++i) {
        [stores[i] compileContentRuleListForIdentifier:@"test" encodedContentRuleList:string.get() completionHandler:^(WKContentRuleList *filter, NSError *error) {
            EXPECT_NOT_NULL(filter);
            EXPECT_NULL(error);
            ++finishedCount;
        }];
    }
    while (finishedCount < totalRequests)
        TestWebKitAPI::Util::spinRunLoop();
}

static NSString *cssDisplayNoneFilter = @"[{\"action\":{\"type\":\"css-display-none\",\"selector\":\".ad, #banner > div:not(.content)\"},\"trigger\":{\"url-filter\":\".*\"}}]";

TEST_F(WKContentRuleListStoreTest, CompileFromBackgroundThread)
{
    RetainPtr store = testRuleListStore();
    __block bool doneCompiling = false;
    dispatch_async(globalDispatchQueueSingleton(QOS_CLASS_DEFAULT, 0), ^{
        [store compileContentRuleListForIdentifier:@"TestRuleList" encodedContentRuleList:cssDisplayNoneFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
            EXPECT_TRUE(isMainThread());
            EXPECT_NOT_NULL(filter);
            EXPECT_NULL(error);
            doneCompiling = true;
        }];
    });
    TestWebKitAPI::Util::run(&doneCompiling);
}

TEST_F(WKContentRuleListStoreTest, InvalidRuleListFromBackgroundThread)
{
    RetainPtr store = testRuleListStore();
    __block bool doneCompiling = false;
    dispatch_async(globalDispatchQueueSingleton(QOS_CLASS_DEFAULT, 0), ^{
        [store compileContentRuleListForIdentifier:@"TestRuleList" encodedContentRuleList:invalidFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
            EXPECT_TRUE(isMainThread());
            EXPECT_NULL(filter);
            EXPECT_EQ(error.code, WKErrorContentRuleListStoreCompileFailed);
            doneCompiling = true;
        }];
    });
    TestWebKitAPI::Util::run(&doneCompiling);
}

TEST_F(WKContentRuleListStoreTest, LookupAndRemoveFromBackgroundThread)
{
    __block bool doneCompiling = false;
    [testRuleListStore() compileContentRuleListForIdentifier:@"TestRuleList" encodedContentRuleList:cssDisplayNoneFilter completionHandler:^(WKContentRuleList *filter, NSError *error) {
        EXPECT_NOT_NULL(filter);
        EXPECT_NULL(error);
        doneCompiling = true;
    }];
    TestWebKitAPI::Util::run(&doneCompiling);

    RetainPtr store = testRuleListStore();
    __block bool doneLookingUp = false;
    dispatch_async(globalDispatchQueueSingleton(QOS_CLASS_DEFAULT, 0), ^{
        [store lookUpContentRuleListForIdentifier:@"TestRuleList" completionHandler:^(WKContentRuleList *filter, NSError *error) {
            EXPECT_TRUE(isMainThread());
            EXPECT_NOT_NULL(filter);
            EXPECT_NULL(error);
            doneLookingUp = true;
        }];
    });
    TestWebKitAPI::Util::run(&doneLookingUp);

    __block bool doneGettingIdentifiers = false;
    dispatch_async(globalDispatchQueueSingleton(QOS_CLASS_DEFAULT, 0), ^{
        [store getAvailableContentRuleListIdentifiers:^(NSArray<NSString *> *identifiers) {
            EXPECT_TRUE(isMainThread());
            EXPECT_EQ(identifiers.count, 1u);
            EXPECT_WK_STREQ(identifiers.firstObject, @"TestRuleList");
            doneGettingIdentifiers = true;
        }];
    });
    TestWebKitAPI::Util::run(&doneGettingIdentifiers);

    __block bool doneRemoving = false;
    dispatch_async(globalDispatchQueueSingleton(QOS_CLASS_DEFAULT, 0), ^{
        [store removeContentRuleListForIdentifier:@"TestRuleList" completionHandler:^(NSError *error) {
            EXPECT_TRUE(isMainThread());
            EXPECT_NULL(error);
            doneRemoving = true;
        }];
    });
    TestWebKitAPI::Util::run(&doneRemoving);
}
