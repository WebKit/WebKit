/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

#import "Helpers/cocoa/HTTPServer.h"
#import "InstanceMethodSwizzler.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestDownloadDelegate.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestProtocol.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "TestURLSchemeHandler.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/ios/UserInterfaceSwizzler.h"
#import <WebCore/LinkDecorationFilteringData.h>
#import <WebKit/WKErrorPrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <pal/cocoa/SPIConstants.h>
#import <pal/spi/cf/CFNetworkSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/HashSet.h>
#import <wtf/RetainPtr.h>
#import <wtf/RunLoop.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/StringBuilder.h>

#if PLATFORM(IOS_FAMILY)
#import "UIKitSPIForTesting.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#endif

#import <pal/cocoa/WebPrivacySoftLink.h>

@interface WPLinkFilteringData (TestSupport)
- (instancetype)initWithQueryParameters:(NSArray<NSString *> *)queryParameters;
- (instancetype)initWithQueryParameters:(NSArray<NSString *> *)queryParameters domains:(NSArray<NSString *> *)domains paths:(NSArray<NSString *> *)paths;
@end

@interface TestWKWebView (TrackingPrevention)
- (id)callAsyncJavaScriptAndWait:(NSString *)script;
- (id)callAsyncJavaScriptAndWait:(NSString *)script arguments:(NSDictionary *)arguments;
@end

@implementation TestWKWebView (TrackingPrevention)

- (CGSize)computeScreenSizeForBindings
{
    NSArray<NSNumber *> *values = [self objectByEvaluatingJavaScript:@"[screen.width, screen.height]"];
    return CGSizeMake(values[0].doubleValue, values[1].doubleValue);
}

- (id)callAsyncJavaScriptAndWait:(NSString *)script
{
    return [self callAsyncJavaScriptAndWait:script arguments:@{ }];
}

- (id)callAsyncJavaScriptAndWait:(NSString *)script arguments:(NSDictionary *)arguments
{
    __block RetainPtr<id> evaluationResult;
    __block bool done = false;
    [self callAsyncJavaScript:script arguments:arguments inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_WK_STREQ(@"", [error.userInfo objectForKey:_WKJavaScriptExceptionMessageErrorKey]);
        EXPECT_WK_STREQ(@"", error.domain);
        EXPECT_EQ(0, error.code);
        evaluationResult = result;
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    return evaluationResult.autorelease();
}

@end

namespace TestWebKitAPI {

#if HAVE(SYSTEM_SUPPORT_FOR_ADVANCED_PRIVACY_PROTECTIONS)

static IMP makeQueryParameterRequestHandler(NSArray<NSString *> *parameters, NSArray<NSString *> *domains, NSArray<NSString *> *paths, bool& didHandleRequest)
{
    return imp_implementationWithBlock([&didHandleRequest, parameters = RetainPtr { parameters }, domains = RetainPtr { domains }, paths = RetainPtr { paths }](WPResources *, WPResourceRequestOptions *, void(^completion)(WPLinkFilteringData *, NSError *)) mutable {
        RunLoop::mainSingleton().dispatch([&didHandleRequest, parameters = WTF::move(parameters), domains = WTF::move(domains), paths = WTF::move(paths), completion = makeBlockPtr(completion)]() mutable {
            RetainPtr data = adoptNS([PAL::allocWPLinkFilteringDataInstance() initWithQueryParameters:parameters.get()
#if defined(HAS_WEB_PRIVACY_LINK_FILTERING_RULE_PATH)
                domains:domains.get() paths:paths.get()
#endif
            ]);
            completion(data.get(), nil);
            didHandleRequest = true;
        });
    });
}

static IMP makeAllowedLinkFilteringDataRequestHandler(NSArray<NSString *> *parameters, NSArray<NSString *> *domains, bool& didHandleRequest)
{
    return imp_implementationWithBlock([&didHandleRequest, parameters = RetainPtr { parameters }, domains = RetainPtr { domains }](WPResources *, WPResourceRequestOptions *, void(^completion)(WPLinkFilteringData *, NSError *)) mutable {
        RunLoop::mainSingleton().dispatch([&didHandleRequest, parameters = WTF::move(parameters), domains = WTF::move(domains), completion = makeBlockPtr(completion)] mutable {
            RetainPtr<WPLinkFilteringData> data;
#if defined(HAS_WEB_PRIVACY_LINK_FILTERING_RULE_PATH)
            if (domains) {
                RetainPtr paths = adoptNS([NSMutableArray<NSString *> new]);
                for (NSUInteger i = 0; i < [parameters count]; ++i)
                    [paths addObject:@""];
                data = adoptNS([PAL::allocWPLinkFilteringDataInstance() initWithQueryParameters:parameters.get() domains:domains.get() paths:paths.get()]);
            }
#endif
            if (!data)
                data = adoptNS([PAL::allocWPLinkFilteringDataInstance() initWithQueryParameters:parameters.get()]);
            completion(data.get(), nil);
            didHandleRequest = true;
        });
    });
}

class AllowedLinkFilteringDataRequestSwizzler {
    WTF_MAKE_NONCOPYABLE(AllowedLinkFilteringDataRequestSwizzler);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(AllowedLinkFilteringDataRequestSwizzler);
public:
    AllowedLinkFilteringDataRequestSwizzler(NSArray<NSString *> *parameters, NSArray<NSString *> *domains = nil)
    {
        swizzle(parameters, domains);
    }

    // Replaces the allowed list and notifies WebKit, as WebPrivacy does after an out-of-band list update.
    void update(NSArray<NSString *> *parameters, NSArray<NSString *> *domains = nil)
    {
        swizzle(parameters, domains);
        [[NSNotificationCenter defaultCenter] postNotificationName:PAL::WPResourceDataChangedNotificationName object:nil userInfo:@{ PAL::WPNotificationUserInfoResourceTypeKey : @(WPResourceTypeAllowedLinkFilteringData) }];
    }

    void waitUntilDidHandleRequest()
    {
        Util::run(&m_didHandleRequest);
    }

private:
    void swizzle(NSArray<NSString *> *parameters, NSArray<NSString *> *domains)
    {
        m_didHandleRequest = false;
        // Ensure that the previous swizzler is destroyed before creating the new one.
        m_swizzler = nullptr;
        m_swizzler = makeUnique<InstanceMethodSwizzler>(
            PAL::getWPResourcesClassSingleton(),
            @selector(requestAllowedLinkFilteringData:completionHandler:),
            makeAllowedLinkFilteringDataRequestHandler(parameters, domains, m_didHandleRequest)
        );
    }

    std::unique_ptr<InstanceMethodSwizzler> m_swizzler;
    bool m_didHandleRequest { false };
};

class QueryParameterRequestSwizzler {
    WTF_MAKE_NONCOPYABLE(QueryParameterRequestSwizzler);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(QueryParameterRequestSwizzler);
public:
    QueryParameterRequestSwizzler(NSArray<NSString *> *parameters, NSArray<NSString *> *domains, NSArray<NSString *> *paths)
    {
        update(parameters, domains, paths);
    }

    void update(NSArray<NSString *> *parameters, NSArray<NSString *> *domains, NSArray<NSString *> *paths)
    {
        m_didHandleRequest = false;
        // Ensure that the previous swizzler is destroyed before creating the new one.
        m_swizzler = nullptr;
        m_swizzler = makeUnique<InstanceMethodSwizzler>(PAL::getWPResourcesClassSingleton(), @selector(requestLinkFilteringData:completionHandler:), makeQueryParameterRequestHandler(parameters, domains, paths, m_didHandleRequest));
        [[NSNotificationCenter defaultCenter] postNotificationName:PAL::WPResourceDataChangedNotificationName object:nil userInfo:@{ PAL::WPNotificationUserInfoResourceTypeKey : @(WPResourceTypeLinkFilteringData) }];
    }

    void waitUntilDidHandleRequest()
    {
        Util::run(&m_didHandleRequest);
    }

private:
    std::unique_ptr<InstanceMethodSwizzler> m_swizzler;
    bool m_didHandleRequest { false };
};
#endif // HAVE(SYSTEM_SUPPORT_FOR_ADVANCED_PRIVACY_PROTECTIONS)

static RetainPtr<TestWKWebView> createWebViewWithAdvancedPrivacyProtections(BOOL enabled = YES, RetainPtr<WKWebpagePreferences>&& preferences = { }, WKWebsiteDataStore *dataStore = nil, BOOL enableResourceLoadStatistics = YES, BOOL enableLinkDecorationFiltering = NO, BOOL enableConsistentLinkDecorationFiltering = NO)
{
    auto store = dataStore ?: WKWebsiteDataStore.nonPersistentDataStore;
    store._resourceLoadStatisticsEnabled = enableResourceLoadStatistics;

    auto policies = enabled
        ? _WKWebsiteNetworkConnectionIntegrityPolicyEnhancedTelemetry | _WKWebsiteNetworkConnectionIntegrityPolicyEnabled | _WKWebsiteNetworkConnectionIntegrityPolicyRequestValidation | _WKWebsiteNetworkConnectionIntegrityPolicySanitizeLookalikeCharacters
        : _WKWebsiteNetworkConnectionIntegrityPolicyNone;

    preferences = preferences ?: adoptNS([WKWebpagePreferences new]);
    [preferences _setNetworkConnectionIntegrityPolicy:policies];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:store];
    [configuration setMediaTypesRequiringUserActionForPlayback:WKAudiovisualMediaTypeNone];
    [configuration setDefaultWebpagePreferences:preferences.get()];
    if (!enabled || enableConsistentLinkDecorationFiltering) {
        unsigned featuresRemaining = 2;
        for (_WKFeature *feature in [WKPreferences _features]) {
            if ([feature.key isEqualToString:@"FilterLinkDecorationByDefaultEnabled"]) {
                if (!enabled && enableLinkDecorationFiltering)
                    [[configuration preferences] _setEnabled:YES forFeature:feature];
                featuresRemaining--;
            }

            if ([feature.key isEqualToString:@"ConsistentQueryParameterFilteringQuirkEnabled"]) {
                [[configuration preferences] _setEnabled:(enableConsistentLinkDecorationFiltering ? YES : NO) forFeature:feature];
                featuresRemaining--;
            }

            if (!featuresRemaining)
                break;
        }
    }

    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    [handler setStartURLSchemeTaskHandler:[](WKWebView *, id<WKURLSchemeTask> task) {
        NSURL *requestedURL = task.request.URL;

        NSString *pathExtension = requestedURL.pathExtension;
        NSString *type = @"text/plain";
        NSString *content;
        if ([pathExtension isEqualToString:@"js"]) {
            type = @"text/javascript";
            if ([requestedURL.path hasSuffix:@"audio-fingerprinting.js"]) {
                auto testJSURL = [NSBundle.test_resourcesBundle URLForResource:@"audio-fingerprinting" withExtension:@"js"];
                RetainPtr jsFileData = adoptNS([[NSData alloc] initWithContentsOfURL:testJSURL]);
                content = [[NSString alloc] initWithData:jsFileData.get() encoding:NSUTF8StringEncoding];
            } else if ([requestedURL.path hasSuffix:@"fingerprint-audio-worklet.js"]) {
                auto testJSURL = [NSBundle.test_resourcesBundle URLForResource:@"fingerprint-audio-worklet" withExtension:@"js"];
                RetainPtr jsFileData = adoptNS([[NSData alloc] initWithContentsOfURL:testJSURL]);
                content = [[NSString alloc] initWithData:jsFileData.get() encoding:NSUTF8StringEncoding];
            } else {
                [task didFailWithError:[NSError errorWithDomain:@"TestWebKitAPI" code:1 userInfo:nil]];
                return;
            }
        } else if ([pathExtension isEqualToString:@"html"]) {
            type = @"text/html";
            auto testURL = [NSBundle.test_resourcesBundle URLForResource:@"audio-fingerprinting" withExtension:@"html"];
            RetainPtr htmlFileData = adoptNS([[NSData alloc] initWithContentsOfURL:testURL]);
            content = [[NSString alloc] initWithData:htmlFileData.get() encoding:NSUTF8StringEncoding];
        } else {
            [task didFailWithError:[NSError errorWithDomain:@"TestWebKitAPI" code:1 userInfo:nil]];
            return;
        }
        RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:requestedURL MIMEType:type expectedContentLength:[content length] textEncodingName:nil]);
        [task didReceiveResponse:response.get()];
        [task didReceiveData:[content dataUsingEncoding:NSUTF8StringEncoding]];
        [task didFinish];
    }];

    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"test"];

    return adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
}

static RetainPtr<TestWKWebView> createWebViewLinkDecorationFiltering(BOOL consistentlyFilterParameters = NO, WKWebsiteDataStore *dataStore = nil)
{
    return createWebViewWithAdvancedPrivacyProtections(
        NO /* advancedPrivacyProtections */
        , { } /* preferences */
        , dataStore
        , YES /* enableResourceLoadStatistics */
        , YES /* enableLinkDecorationFiltering */
        , consistentlyFilterParameters
    );
}

#if HAVE(SYSTEM_SUPPORT_FOR_ADVANCED_PRIVACY_PROTECTIONS)

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersWhenPrivacyProtectionsAreDisabled)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };

    RetainPtr webView = createWebViewLinkDecorationFiltering();
    auto url = [NSURL URLWithString:@"https://bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://bundle-file/simple.html?garply=20", [webView URL].absoluteString);
}

TEST(AdvancedPrivacyProtections, ConsistentlyRemoveTrackingQueryParametersWhenPrivacyProtectionsAreDisabled)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };

    RetainPtr webView = createWebViewLinkDecorationFiltering(YES);
    auto url = [NSURL URLWithString:@"https://bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ(@"https://bundle-file/simple.html?garply=20", [webView URL].absoluteString);
}

TEST(AdvancedPrivacyProtections, DoNotRemoveTrackingQueryParametersWhenResourceLoadStatisticsAreDisabled)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };

    auto webView = createWebViewWithAdvancedPrivacyProtections(NO, { }, nil, NO);
    auto url = [NSURL URLWithString:@"https://bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40", [webView URL].absoluteString);
}

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersWhenNavigating)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    auto url = [NSURL URLWithString:@"https://bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://bundle-file/simple.html?garply=20", [webView URL].absoluteString);
}

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersWhenNavigatingWithContentBlockersDisabled)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };

    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setContentBlockersEnabled:NO];
    auto webView = createWebViewWithAdvancedPrivacyProtections(YES, preferences.get());
    auto url = [NSURL URLWithString:@"https://bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://bundle-file/simple.html?garply=20", [webView URL].absoluteString);
}

#if defined(HAS_WEB_PRIVACY_LINK_FILTERING_RULE_PATH)
TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersByDomain)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"a.com", @"", @"" ], @[ @"", @"", @"" ] };

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    auto url = [NSURL URLWithString:@"https://b.com/bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://b.com/bundle-file/simple.html?foo=10&garply=20", [webView URL].absoluteString);

    url = [NSURL URLWithString:@"https://a.com/bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://a.com/bundle-file/simple.html?garply=20", [webView URL].absoluteString);
}

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersByPath)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"/abc/", @"", @"" ] };

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    auto url = [NSURL URLWithString:@"https://bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://bundle-file/simple.html?foo=10&garply=20", [webView URL].absoluteString);

    url = [NSURL URLWithString:@"https://bundle-file/abc/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://bundle-file/abc/simple.html?garply=20", [webView URL].absoluteString);
}

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersByDomainAndPath)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"a.com", @"", @"" ], @[ @"/abc/", @"", @"" ] };

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    auto url = [NSURL URLWithString:@"https://b.com/bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://b.com/bundle-file/simple.html?foo=10&garply=20", [webView URL].absoluteString);

    url = [NSURL URLWithString:@"https://a.com/bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://a.com/bundle-file/simple.html?foo=10&garply=20", [webView URL].absoluteString);

    url = [NSURL URLWithString:@"https://b.com/bundle-file/abc/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://b.com/bundle-file/abc/simple.html?foo=10&garply=20", [webView URL].absoluteString);

    url = [NSURL URLWithString:@"https://a.com/bundle-file/abc/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://a.com/bundle-file/abc/simple.html?garply=20", [webView URL].absoluteString);
}

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersByPercentEncodedPath)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"/abc/", @"", @"" ] };

    // "/%61%62%63/" is "/abc/" with every letter percent-encoded.
    auto webView = createWebViewWithAdvancedPrivacyProtections();
    auto url = [NSURL URLWithString:@"https://bundle-file/%61%62%63/simple.html?foo=10&garply=20&bar=30&baz=40"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://bundle-file/%61%62%63/simple.html?garply=20", [webView URL].absoluteString);
}
#endif

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersWhenCopyingURL)
{
#if PLATFORM(MAC)
    auto pasteboard = NSPasteboard.generalPasteboard;
    [pasteboard clearContents];
#else
    auto pasteboard = UIPasteboard.generalPasteboard;
    pasteboard.items = @[ ];
#endif

    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    auto url = [NSURL URLWithString:@"https://bundle-file/clipboard.html"];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];

    auto arguments = @{
        @"type" : @"text/plain",
        @"string" : @"http://example.com?foo=09847029&hello=world"
    };

    [webView callAsyncJavaScriptAndWait:@"writeStringToClipboard(type, string)" arguments:arguments];
#if PLATFORM(MAC)
    auto copiedString = [pasteboard stringForType:NSPasteboardTypeString];
#else
    auto copiedString = dynamic_objc_cast<NSString>([pasteboard valueForPasteboardType:UTTypeUTF8PlainText.identifier]);
#endif
    EXPECT_WK_STREQ("http://example.com/?hello=world", copiedString);
}

#if PLATFORM(MAC)

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersWhenCopyingSelectionContainingLink)
{
    auto pasteboard = NSPasteboard.generalPasteboard;
    [pasteboard clearContents];

    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    [webView synchronouslyLoadHTMLString:@"<body>before <a href='https://webkit.org/path?foo=123&hello=world#frag'>decorated</a> middle <a href='https://webkit.org/clean?hello=world'>clean</a> after</body>"];
    [webView selectAll:nil];
    [webView copy:nil];
    [webView waitForNextPresentationUpdate];

    RetainPtr html = [pasteboard stringForType:NSPasteboardTypeHTML];
    EXPECT_TRUE([html containsString:@"href=\"https://webkit.org/path?hello=world#frag\""]);
    EXPECT_TRUE([html containsString:@"href=\"https://webkit.org/clean?hello=world\""]);
    EXPECT_FALSE([html containsString:@"foo="]);

    RetainPtr rtfData = [pasteboard dataForType:NSPasteboardTypeRTF];
    ASSERT_NOT_NULL(rtfData.get());
    RetainPtr attributedString = adoptNS([[NSAttributedString alloc] initWithRTF:rtfData.get() documentAttributes:nil]);
    auto linkAtSubstring = [&](NSString *substring) -> RetainPtr<NSString> {
        auto range = [[attributedString string] rangeOfString:substring];
        if (range.location == NSNotFound)
            return nil;
        id link = [attributedString attribute:NSLinkAttributeName atIndex:range.location effectiveRange:nullptr];
        if (auto *url = dynamic_objc_cast<NSURL>(link))
            return url.absoluteString;
        return dynamic_objc_cast<NSString>(link);
    };
    EXPECT_WK_STREQ("https://webkit.org/path?hello=world#frag", linkAtSubstring(@"decorated").get());
    EXPECT_WK_STREQ("https://webkit.org/clean?hello=world", linkAtSubstring(@"clean").get());
}

#endif // PLATFORM(MAC)

static void copyURLWithQueryParameters()
{
    auto stringToCopy = @"https://webkit.org/?foo=20&garply=hello";
#if PLATFORM(MAC)
    auto pasteboard = NSPasteboard.generalPasteboard;
    [pasteboard declareTypes:@[NSPasteboardTypeString] owner:nil];
    [pasteboard setString:stringToCopy forType:NSPasteboardTypeURL];
    [pasteboard setString:stringToCopy forType:NSPasteboardTypeString];
#else
    auto pasteboard = UIPasteboard.generalPasteboard;
    [pasteboard setValue:[NSURL URLWithString:stringToCopy] forPasteboardType:UTTypeURL.identifier];
    [pasteboard setValue:stringToCopy forPasteboardType:UTTypeUTF8PlainText.identifier];
#endif
}

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersFromDataTransferWhenPastingURL)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };
    copyURLWithQueryParameters();

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    [webView synchronouslyLoadTestPageNamed:@"DataTransfer"];
    [webView paste:nil];

    EXPECT_WK_STREQ("https://webkit.org/?garply=hello", [webView stringByEvaluatingJavaScript:@"textData.textContent"]);
    EXPECT_WK_STREQ("https://webkit.org/?garply=hello", [webView stringByEvaluatingJavaScript:@"urlData.textContent"]);
}

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersWhenPastingURL)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };
    copyURLWithQueryParameters();

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    [webView _setEditable:YES];
    [webView synchronouslyLoadHTMLString:@"<body></body><script>document.body.focus()</script>"];
    [webView paste:nil];

    EXPECT_WK_STREQ("https://webkit.org/?garply=hello", [[webView contentsAsString] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]);
    EXPECT_WK_STREQ("https://webkit.org/?garply=hello", [webView stringByEvaluatingJavaScript:@"document.querySelector('a').href"]);
}

TEST(AdvancedPrivacyProtections, UpdateTrackingQueryParametersAfterInitialization)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };
    auto url = [NSURL URLWithString:@"https://bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://bundle-file/simple.html?garply=20&bar=30&baz=40", [webView URL].absoluteString);

    swizzler.update(@[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ]);
    swizzler.waitUntilDidHandleRequest();

    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://bundle-file/simple.html?garply=20", [webView URL].absoluteString);
}

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersFromListAfterInitialization)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };
    auto url = [NSURL URLWithString:@"https://bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40"];

    RetainPtr webView = createWebViewLinkDecorationFiltering();
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://bundle-file/simple.html?garply=20", [webView URL].absoluteString);

    swizzler.update(@[ @"foo" ], @[ @"" ], @[ @"" ]);
    swizzler.waitUntilDidHandleRequest();

    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:url]];
    EXPECT_WK_STREQ("https://bundle-file/simple.html?garply=20&bar=30&baz=40", [webView URL].absoluteString);
}

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersWhenDecidingNavigationPolicy)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    [webView synchronouslyLoadHTMLString:@"<body><a href='https://bundle-file/simple.html?foo=10&garply=20&bar=30&baz=40'>Link</a></body>"];

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    bool didCallDecisionHandler = false;
    RetainPtr<NSURL> targetURL;
    [navigationDelegate setDecidePolicyForNavigationAction:[&](WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        targetURL = action.request.URL;
        didCallDecisionHandler = true;
        decisionHandler(WKNavigationActionPolicyCancel);
    }];

    [webView objectByEvaluatingJavaScript:@"document.querySelector('a').click()"];
    Util::run(&didCallDecisionHandler);

    EXPECT_WK_STREQ([targetURL absoluteString], "https://bundle-file/simple.html?garply=20");
}

TEST(AdvancedPrivacyProtections, DoNotRemoveTrackingQueryParametersWhenRestoringFromBackForwardCache)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/first"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView objectByEvaluatingJavaScript:@"history.replaceState(null, '', '?foo=10&garply=20'); addEventListener('pageshow', event => window.wasPersisted = event.persisted); true"];
    EXPECT_WK_STREQ("https://webkit.org/first?foo=10&garply=20", [webView URL].absoluteString);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/second"]]];
    [navigationDelegate waitForDidFinishNavigation];

    bool didFinishNavigation = false;
    bool didTerminateWebProcess = false;
    bool done = false;
    [navigationDelegate setDidFinishNavigation:[&](WKWebView *, WKNavigation *) {
        didFinishNavigation = true;
        done = true;
    }];
    [navigationDelegate setWebContentProcessDidTerminate:[&](WKWebView *, _WKProcessTerminationReason) {
        didTerminateWebProcess = true;
        done = true;
    }];

    [webView goBack];
    Util::run(&done);

    EXPECT_FALSE(didTerminateWebProcess);
    EXPECT_TRUE(didFinishNavigation);
    EXPECT_WK_STREQ("https://webkit.org/first?foo=10&garply=20", [webView URL].absoluteString);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.wasPersisted"] boolValue]);
}

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersWhenGoingBackWithoutBackForwardCache)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    [[[webView configuration] preferences] _setUsesPageCache:NO];
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/first"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView objectByEvaluatingJavaScript:@"history.replaceState(null, '', '?foo=10&garply=20'); true"];
    EXPECT_WK_STREQ("https://webkit.org/first?foo=10&garply=20", [webView URL].absoluteString);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/second"]]];
    [navigationDelegate waitForDidFinishNavigation];

    bool didFinishNavigation = false;
    bool didTerminateWebProcess = false;
    bool done = false;
    [navigationDelegate setDidFinishNavigation:[&](WKWebView *, WKNavigation *) {
        didFinishNavigation = true;
        done = true;
    }];
    [navigationDelegate setWebContentProcessDidTerminate:[&](WKWebView *, _WKProcessTerminationReason) {
        didTerminateWebProcess = true;
        done = true;
    }];

    [webView goBack];
    Util::run(&done);

    EXPECT_FALSE(didTerminateWebProcess);
    EXPECT_TRUE(didFinishNavigation);
    EXPECT_WK_STREQ("https://webkit.org/first?garply=20", [webView URL].absoluteString);
}

TEST(AdvancedPrivacyProtections, RemoveTrackingQueryParametersForMainFrameMainResourcesOnly)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockThis" ], @[ @"" ], @[ @"" ] };

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);

    __block Vector<std::pair<String, String>> adjustedURLStrings;
    [navigationDelegate setDidChangeLookalikeCharactersFromURL:^(WKWebView *, NSURL *originalURL, NSURL *adjustedURL) {
        adjustedURLStrings.append({ { originalURL.absoluteString }, { adjustedURL.absoluteString } });
    }];

    [webView setNavigationDelegate:navigationDelegate.get()];

    RetainPtr url = [NSURL URLWithString:@"https://bundle-file/simple.html?blockThis=yes"];
    [webView loadRequest:[NSURLRequest requestWithURL:url.get()]];
    [navigationDelegate waitForDidFinishNavigation];

    auto appendAndLoadElement = [&](NSString *tagName, NSString *source) {
        [webView callAsyncJavaScriptAndWait:[NSString stringWithFormat:@"return new Promise(resolve => {"
            "  const element = document.createElement('%@');"
            "  element.addEventListener('load', () => resolve(true));"
            "  element.addEventListener('error', () => resolve(false));"
            "  element.src = '%@';"
            "  document.body.appendChild(element);"
            "});", tagName, source]];
    };

    appendAndLoadElement(@"img", @"https://bundle-file/icon.png?blockThis=notThisOne");
    appendAndLoadElement(@"script", @"https://bundle-file/deferred-script.js?blockThis=notThisEither");
    appendAndLoadElement(@"iframe", @"https://bundle-file/simple2.html?blockThis=andNotThisOne");

    EXPECT_EQ(adjustedURLStrings.size(), 1U);
    {
        auto& [original, adjusted] = adjustedURLStrings[0];
        EXPECT_WK_STREQ([url absoluteString], original);
        EXPECT_WK_STREQ("https://bundle-file/simple.html", adjusted);
    }
}

TEST(AdvancedPrivacyProtections, TrackingQueryParametersWith8BitValues)
{
    [TestProtocol registerWithScheme:@"https"];
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };
    RetainPtr webView = createWebViewLinkDecorationFiltering();
    RetainPtr webViewWithFiltering = createWebViewLinkDecorationFiltering(YES);

    auto testURL = [&](NSString *urlString, NSString *expectedResultWith8BitValue, NSString *expectedResultWithout8BitValue) {
        // Reset page to avoid same-site navigation.
        [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/bundle-file/simple.html"]]];
        [webViewWithFiltering synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/bundle-file/simple.html"]]];

        [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:urlString]]];
        EXPECT_WK_STREQ(expectedResultWith8BitValue, [webView URL].absoluteString);

        [webViewWithFiltering synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:urlString]]];
        EXPECT_WK_STREQ(expectedResultWithout8BitValue, [webViewWithFiltering URL].absoluteString);
    };

    testURL(@"https://bundle-file/simple.html?foo=0", @"https://bundle-file/simple.html", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=256", @"https://bundle-file/simple.html", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=aaa", @"https://bundle-file/simple.html", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=-01", @"https://bundle-file/simple.html", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=0000", @"https://bundle-file/simple.html", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=1+&bar=2", @"https://bundle-file/simple.html?bar=2", @"https://bundle-file/simple.html?bar=2");
    testURL(@"https://bundle-file/simple.html?foo=1%20&bar=2", @"https://bundle-file/simple.html?bar=2", @"https://bundle-file/simple.html?bar=2");
    testURL(@"https://bundle-file/simple.html?foo=000&level=high", @"https://bundle-file/simple.html?foo=000&level=high", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=010&level=high", @"https://bundle-file/simple.html?foo=010&level=high", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=255&level=high", @"https://bundle-file/simple.html?foo=255&level=high", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=123&foo=045&foo=200&level=high", @"https://bundle-file/simple.html?foo=123&level=high", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=abc&foo=045&foo=200&level=high", @"https://bundle-file/simple.html?foo=045&level=high", @"https://bundle-file/simple.html");

    testURL(@"https://bundle-file/simple.html?foo=%2B12&level=high", @"https://bundle-file/simple.html?level=high", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=%2b12&level=high", @"https://bundle-file/simple.html?level=high", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=%31%32%33&level=high", @"https://bundle-file/simple.html?level=high", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?foo=1%323&level=high", @"https://bundle-file/simple.html?level=high", @"https://bundle-file/simple.html");
    testURL(@"https://bundle-file/simple.html?f%6Fo=123&level=high", @"https://bundle-file/simple.html?level=high", @"https://bundle-file/simple.html");
}

TEST(AdvancedPrivacyProtections, ApplyNavigationalProtectionsAfterMultiplePSON)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo", @"bar", @"baz" ], @[ @"", @"", @"" ], @[ @"", @"", @"" ] };
    HTTPServer server({
        { "/landing"_s, { "<script>window.result = document.referrer;</script>"_s } },
        { "/landing?garply=20"_s, { } }
    }, HTTPServer::Protocol::Http);

    auto refreshHeaderContent = makeString("1;URL=http://127.0.0.1:"_s, server.port(), "/landing?foo=10&garply=20&bar=30&baz=40"_s);
    server.addResponse("/"_s, { { { "Cross-Origin-Opener-Policy"_s, "same-origin"_s }, { "Refresh"_s, refreshHeaderContent } }, "body"_s });

    auto webView = createWebViewWithAdvancedPrivacyProtections(NO);
    __block bool didCallDecisionHandler { false };
    __block bool finishedSuccessfully { false };
    __block RetainPtr<NSURL> targetURL;

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if ([action.request.URL.host isEqualToString:@"127.0.0.1"])
            didCallDecisionHandler = true;
        targetURL = action.request.URL;
        preferences._networkConnectionIntegrityPolicy = _WKWebsiteNetworkConnectionIntegrityPolicyEnabled | _WKWebsiteNetworkConnectionIntegrityPolicySanitizeLookalikeCharacters;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedSuccessfully = true;
    };
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:makeString("http://localhost:"_s, server.port(), "/"_s).createNSString().get()]).get()]).get()];
    Util::run(&didCallDecisionHandler);
    finishedSuccessfully = false;
    Util::run(&finishedSuccessfully);

    NSString *result = [webView objectByEvaluatingJavaScript:@"location.href"];
    EXPECT_WK_STREQ(result, makeString("http://127.0.0.1:"_s, server.port(), "/landing?garply=20"_s));

    result = [webView objectByEvaluatingJavaScript:@"window.result"];
    EXPECT_WK_STREQ(@"", result);
}

TEST(AdvancedPrivacyProtections, DoNotHideReferrerInPopupWindow)
{
    HTTPServer server({ { "/popup"_s, { "<body><h1>popup</h1></body>"_s } } }, HTTPServer::Protocol::Http);
    server.addResponse("/main"_s, { makeString("<body><h1>main</h1><script src='http://localhost:"_s, server.port(), "/show-popup.js'></script></body>"_s) });
    server.addResponse("/show-popup.js"_s, { makeString("open('http://localhost:"_s, server.port(), "/popup', 'Popup', 'width=400,height=300')"_s) });

    bool popupDidFinishNavigation = false;
    RetainPtr popupNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [popupNavigationDelegate setDidFinishNavigation:[&](WKWebView *, WKNavigation *) {
        popupDidFinishNavigation = true;
    }];

    RetainPtr<TestWKWebView> popupWebView;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [uiDelegate setCreateWebViewWithConfiguration:[&](WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *) -> WKWebView * {
        popupWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 300) configuration:configuration]);
        [popupWebView setNavigationDelegate:popupNavigationDelegate.get()];
        return popupWebView.get();
    }];

    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setPopUpPolicy:_WKWebsitePopUpPolicyAllow];

    RetainPtr webView = createWebViewWithAdvancedPrivacyProtections(YES, WTF::move(preferences));
    [webView setUIDelegate:uiDelegate.get()];

    // Load the main page on 127.0.0.1, which opens a cross-origin popup window on localhost.
    auto mainURLPrefix = "http://127.0.0.1:"_s;
    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:makeString(mainURLPrefix, server.port(), "/main"_s).createNSString().get()]).get()]).get()];

    // Wait for the popup window to finish loading.
    Util::waitForConditionWithLogging([&] {
        return popupDidFinishNavigation;
    }, 5, @"Timed out while waiting for popup window to load");

    // Confirm that the popup window has access to the document referrer.
    String referrerFromPopup = [popupWebView stringByEvaluatingJavaScript:@"document.referrer"];
    EXPECT_TRUE(referrerFromPopup.startsWith(mainURLPrefix));
}

static RetainPtr<TestWKWebView> setUpWebViewForTestingQueryParameterHiding(NSString *pageSource, NSString *requestURLString, NSString *referrer = @"https://webkit.org", bool enableDocumentURLMutation = true)
{
    auto *store = WKWebsiteDataStore.nonPersistentDataStore;
    store._resourceLoadStatisticsEnabled = YES;

    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setNetworkConnectionIntegrityPolicy:_WKWebsiteNetworkConnectionIntegrityPolicyEnabled];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:store];
    [configuration setDefaultWebpagePreferences:preferences.get()];
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"DocumentURLMutationByDefaultEnabled"]) {
            [[configuration preferences] _setEnabled:enableDocumentURLMutation forFeature:feature];
            break;
        }
    }

    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    [handler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        NSString *type = nil;
        NSString *result = nil;
        NSString *host = task.request.URL.host;
        if ([path containsString:@"index.html"]) {
            result = pageSource;
            type = @"text/html";
        } else if ([path containsString:@"script-noop.js"]) {
            result = @"while (false);";
            type = @"text/javascript";
        } else if ([path containsString:@"script-origin.js"]) {
            result = [NSString stringWithFormat:@"results.push(`%@: ${document.domain} ${window.origin}`)", host];
            type = @"text/javascript";
        } else if ([path containsString:@"script-set-domain.js"]) {
            result = [NSString stringWithFormat:@"try { document.domain = 'zero.firstparty.com'; results.push(`%@: ${document.domain}`); } catch (e) { results.push(`%@: ${e.name}`); }", host, host];
            type = @"text/javascript";
        } else if ([path containsString:@"script.js"]) {
            result = [NSString stringWithFormat:@"results.push(`%@: ${document.URL}`)", host];
            type = @"text/javascript";
        } else if ([path containsString:@"script-async.js"]) {
            result = [NSString stringWithFormat:@"setTimeout(() => results.push(`%@: ${document.URL}`), 0)", host];
            type = @"text/javascript";
        }

        if (!result) {
            [task didFailWithError:[NSError errorWithDomain:@"TestWebKitAPI" code:1 userInfo:nil]];
            return;
        }

        RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:type expectedContentLength:[result length] textEncodingName:nil]);
        [task didReceiveResponse:response.get()];
        [task didReceiveData:[result dataUsingEncoding:NSUTF8StringEncoding]];
        [task didFinish];
    }];

    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"custom"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:@"about:blank"]).get()]).get()];

    RetainPtr request = adoptNS([[NSMutableURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:requestURLString]).get()]);
    [request setValue:referrer forHTTPHeaderField:@"referer"];
    [webView synchronouslyLoadRequest:request.get()];
    [webView callAsyncJavaScriptAndWait:@"return new Promise(resolve => setTimeout(resolve, 0))"];

    return webView;
}

TEST(AdvancedPrivacyProtections, HideQueryParametersAfterCrossSiteNavigation)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };

    auto webView = setUpWebViewForTestingQueryParameterHiding(@"<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "        <script src='custom://thirdparty/script-noop.js'></script>"
        "        <script>"
        "        window.results = [`firstparty: ${document.URL}`]"
        "        </script>"
        "        <script src='custom://firstparty/script.js'></script>"
        "        <script src='custom://thirdparty/script.js'></script>"
        "        <script src='custom://firstparty/script-async.js'></script>"
        "        <script src='custom://thirdparty/script-async.js'></script>"
        "    </head>"
        "    <body>Hello world</body>"
        "</html>", @"custom://firstparty/index.html?hello=123&world=456");

    NSArray<NSString *> *results = [webView objectByEvaluatingJavaScript:@"window.results"];

    constexpr auto* expectedFirstPartyResult = "firstparty: custom://firstparty/index.html?hello=123&world=456";
    constexpr auto* expectedThirdPartyResult = "thirdparty: custom://firstparty/index.html";

    EXPECT_EQ(5U, results.count);
    EXPECT_WK_STREQ(expectedFirstPartyResult, results[0]);
    EXPECT_WK_STREQ(expectedFirstPartyResult, results[1]);
    EXPECT_WK_STREQ(expectedThirdPartyResult, results[2]);
    EXPECT_WK_STREQ(expectedFirstPartyResult, results[3]);
    EXPECT_WK_STREQ(expectedThirdPartyResult, results[4]);
}

TEST(AdvancedPrivacyProtections, DoNotHideQueryParametersForFirstPartyScript)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };

    auto webView = setUpWebViewForTestingQueryParameterHiding(@"<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "        <script>"
        "        window.results = [];"
        "        </script>"
        "        <script src='custom://thirdparty/script-noop.js'></script>"
        "        <script src='custom://firstparty.com/script.js'></script>"
        "        <script src='custom://firstparty.co.jp/script.js'></script>"
        "        <script src='custom://firstparty.co/script.js'></script>"
        "        <script src='custom://hello.firstparty.net/script.js'></script>"
        "        <script src='custom://notfirstparty.co.uk/script.js'></script>"
        "        <script src='custom://firstparty.nope.co.uk/script.js'></script>"
        "    </head>"
        "    <body>Hello world</body>"
        "</html>", @"custom://firstparty.co.uk/index.html?hello=123");

    NSArray<NSString *> *results = [webView objectByEvaluatingJavaScript:@"window.results"];

    EXPECT_EQ(6U, results.count);
    EXPECT_WK_STREQ("firstparty.com: custom://firstparty.co.uk/index.html?hello=123", results[0]);
    EXPECT_WK_STREQ("firstparty.co.jp: custom://firstparty.co.uk/index.html?hello=123", results[1]);
    EXPECT_WK_STREQ("firstparty.co: custom://firstparty.co.uk/index.html?hello=123", results[2]);
    EXPECT_WK_STREQ("hello.firstparty.net: custom://firstparty.co.uk/index.html?hello=123", results[3]);
    EXPECT_WK_STREQ("notfirstparty.co.uk: custom://firstparty.co.uk/index.html", results[4]);
    EXPECT_WK_STREQ("firstparty.nope.co.uk: custom://firstparty.co.uk/index.html", results[5]);
}

TEST(AdvancedPrivacyProtections, DoNotHideQueryParametersAfterEffectiveSameSiteNavigation)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };

    auto webView = setUpWebViewForTestingQueryParameterHiding(@"<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "        <script>"
        "        window.results = [];"
        "        </script>"
        "        <script src='custom://thirdparty/script-noop.js'></script>"
        "        <script src='custom://thirdparty/script.js'></script>"
        "    </head>"
        "    <body>Hello world</body>"
        "</html>", @"custom://firstparty.co.uk/index.html?hello=123", @"custom://firstparty.com");

    NSArray<NSString *> *results = [webView objectByEvaluatingJavaScript:@"window.results"];

    EXPECT_EQ(1U, results.count);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.co.uk/index.html?hello=123", results[0]);
}

#if defined(HAS_WEB_PRIVACY_LINK_FILTERING_RULE_PATH)

TEST(AdvancedPrivacyProtections, UpdateAllowedQueryParametersAfterInitialization)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ], @[ @"firstparty" ] };

    // The allowed list is cached for the lifetime of the UI process, so earlier tests (or WebPrivacy's own
    // background sync) may have left a different list behind. Force a refetch so this test starts from its own list.
    // A web view must exist first, since WebKit only starts observing list updates once a page is created.
    RetainPtr observerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100)]);
    allowListSwizzler.update(@[ @"preserveMe" ], @[ @"firstparty" ]);
    allowListSwizzler.waitUntilDidHandleRequest();

    NSString *pageSource = @"<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "        <script>"
        "        window.results = [];"
        "        </script>"
        "        <script src='custom://thirdparty/script.js'></script>"
        "    </head>"
        "    <body>Hello world</body>"
        "</html>";
    NSString *urlString = @"custom://firstparty/index.html?preserveMe=1&hello=2";

    auto webView = setUpWebViewForTestingQueryParameterHiding(pageSource, urlString);
    NSArray<NSString *> *results = [webView objectByEvaluatingJavaScript:@"window.results"];
    EXPECT_EQ(1U, results.count);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty/index.html?preserveMe=1", results.firstObject);

    // An out-of-band update that removes one allowed parameter and adds another must reach the already-running web process.
    allowListSwizzler.update(@[ @"hello" ], @[ @"firstparty" ]);
    allowListSwizzler.waitUntilDidHandleRequest();

    RetainPtr request = adoptNS([[NSMutableURLRequest alloc] initWithURL:[NSURL URLWithString:urlString]]);
    [request setValue:@"https://webkit.org" forHTTPHeaderField:@"referer"];
    [webView synchronouslyLoadRequest:request.get()];
    [webView callAsyncJavaScriptAndWait:@"return new Promise(resolve => setTimeout(resolve, 0))"];

    results = [webView objectByEvaluatingJavaScript:@"window.results"];
    EXPECT_EQ(1U, results.count);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty/index.html?hello=2", results.firstObject);
}

#endif // defined(HAS_WEB_PRIVACY_LINK_FILTERING_RULE_PATH)

static RetainPtr<TestWKWebView> setUpWebViewForTestingTrackerDomainBlocking(String nonTrackerFramePageSource, String subFramePageSource, NSString *requestURLString)
{
    HTTPServer httpsServer({
        { "/"_s, { { }, nonTrackerFramePageSource } },
        { "/subframe"_s, { { }, subFramePageSource } },
        { "/initialize"_s, { { }, "initialize"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPSProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPSProxyPort: @(httpsServer.port())
    }];
    RetainPtr store = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    store.get()._resourceLoadStatisticsEnabled = YES;

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:store.get()];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:@"https://webkit.org/initialize"]).get()]).get()];
    [navigationDelegate waitForDidFinishNavigation];

    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:requestURLString]).get()]).get()];
    [navigationDelegate waitForDidFinishNavigation];

    [webView callAsyncJavaScriptAndWait:@"return new Promise(resolve => setTimeout(resolve, 0))"];

    return webView;
}

class DocumentURLMutationDataScope {
    WTF_MAKE_NONCOPYABLE(DocumentURLMutationDataScope);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(DocumentURLMutationDataScope);
public:
    explicit DocumentURLMutationDataScope(NSString *json)
        : m_dataStore { WKWebsiteDataStore.nonPersistentDataStore }
    {
        set(json);
    }

    ~DocumentURLMutationDataScope()
    {
        set(@"[]");
    }

private:
    void set(NSString *json)
    {
        __block bool done = false;
        [m_dataStore _setDocumentURLMutationDataForTesting:json completionHandler:^{
            done = true;
        }];
        Util::run(&done);
    }

    RetainPtr<WKWebsiteDataStore> m_dataStore;
};

// Returns what a first-party inline script and a third-party script see for document.URL, in that order.
// The referrer is the navigation source.
static RetainPtr<NSArray<NSString *>> documentURLsSeenByScripts(NSString *requestURLString, bool enableDocumentURLMutation = true, NSString *referrer = @"https://webkit.org")
{
    auto webView = setUpWebViewForTestingQueryParameterHiding(@"<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "        <script src='custom://thirdparty/script-noop.js'></script>"
        "        <script>"
        "        window.results = [`firstparty: ${document.URL}`]"
        "        </script>"
        "        <script src='custom://thirdparty/script.js'></script>"
        "    </head>"
        "    <body>Hello world</body>"
        "</html>", requestURLString, referrer, enableDocumentURLMutation);

    return [webView objectByEvaluatingJavaScript:@"window.results"];
}

TEST(AdvancedPrivacyProtections, HidePathMatchingLinkComponentRule)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"[{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\", \"path\": \"/status/\", \"pattern\": \"[A-Za-z0-9]{19}\" }]" };

    auto results = documentURLsSeenByScripts(@"custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20");

    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("firstparty: custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20", [results objectAtIndex:0]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/", [results objectAtIndex:1]);
}

TEST(AdvancedPrivacyProtections, HidePathMatchingLinkComponentRuleWithPercentEncodedPathConstraint)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"[{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\", \"path\": \"/status/\", \"pattern\": \"[A-Za-z0-9]{19}\" }]" };

    // "/%73tatus/" is "/status/" with the "s" percent-encoded.
    auto results = documentURLsSeenByScripts(@"custom://firstparty.com/%73tatus/index.html/AbCdEfGhIjKlMnOpQrS/20");

    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("firstparty: custom://firstparty.com/%73tatus/index.html/AbCdEfGhIjKlMnOpQrS/20", [results objectAtIndex:0]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/", [results objectAtIndex:1]);
}

TEST(AdvancedPrivacyProtections, wwwee232  )
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"[{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\", \"path\": \"/status/\", \"pattern\": \"[A-Za-z0-9]{19}\" }]" };

    // "AbCdEfGhIjKlMnOpQr%53" is "AbCdEfGhIjKlMnOpQrS" with the final "S" percent-encoded.
    auto results = documentURLsSeenByScripts(@"custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQr%53/20");

    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("firstparty: custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQr%53/20", [results objectAtIndex:0]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/", [results objectAtIndex:1]);
}

TEST(AdvancedPrivacyProtections, DoNotHideLinkComponentsWhenFeatureIsDisabled)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"["
        "{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\", \"path\": \"/status/\", \"pattern\": \"[A-Za-z0-9]{19}\" },"
        "{ \"component\": \"subdomain\", \"key\": \"subdomain[2]\", \"subdomain\": \"login\", \"domain\": \"firstparty.com\", \"pattern\": \"[A-Za-z0-9]{19}\" }"
    "]" };

    // Both rules match these URLs, but DocumentURLMutationByDefaultEnabled is off, so neither may take effect.
    auto pathResults = documentURLsSeenByScripts(@"custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20", false);
    EXPECT_EQ(2U, [pathResults count]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20", [pathResults objectAtIndex:1]);

    auto subdomainResults = documentURLsSeenByScripts(@"custom://login.AbCdEfGhIjKlMnOpQrS.zero.firstparty.com/index.html", false);
    EXPECT_EQ(2U, [subdomainResults count]);
    EXPECT_WK_STREQ("thirdparty: custom://login.AbCdEfGhIjKlMnOpQrS.zero.firstparty.com/index.html", [subdomainResults objectAtIndex:1]);
}

TEST(AdvancedPrivacyProtections, DoNotHidePathWhenLinkComponentRuleDoesNotMatch)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"["
        // The segment at index 3 is too short for the pattern.
        "{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\", \"pattern\": \"[A-Za-z0-9]{24,26}\" },"
        // The path doesn't contain the required string.
        "{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\", \"path\": \"/other/\", \"pattern\": \"[A-Za-z0-9]{19}\" },"
        // The rule is for a different domain.
        "{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"example.org\", \"pattern\": \"[A-Za-z0-9]{19}\" }"
    "]" };

    auto results = documentURLsSeenByScripts(@"custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20");

    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20", [results objectAtIndex:1]);
}

TEST(AdvancedPrivacyProtections, HideSubdomainsMatchingLinkComponentRule)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"[{ \"component\": \"subdomain\", \"key\": \"subdomain[2]\", \"subdomain\": \"login\", \"domain\": \"firstparty.com\", \"pattern\": \"[A-Za-z0-9]{19}\" }]" };

    auto results = documentURLsSeenByScripts(@"custom://login.AbCdEfGhIjKlMnOpQrS.zero.firstparty.com/index.html");

    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("firstparty: custom://login.AbCdEfGhIjKlMnOpQrS.zero.firstparty.com/index.html", [results objectAtIndex:0]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/index.html", [results objectAtIndex:1]);
}

TEST(AdvancedPrivacyProtections, DoNotHideSubdomainsWhenLinkComponentRuleDoesNotMatch)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"["
        // The URL has no subdomain named "account".
        "{ \"component\": \"subdomain\", \"key\": \"subdomain[2]\", \"subdomain\": \"account\", \"domain\": \"firstparty.com\", \"pattern\": \"[A-Za-z0-9]{19}\" },"
        // The label at index 3 is "zero", which doesn't match the pattern.
        "{ \"component\": \"subdomain\", \"key\": \"subdomain[3]\", \"domain\": \"firstparty.com\", \"pattern\": \"[A-Za-z0-9]{19}\" }"
    "]" };

    auto results = documentURLsSeenByScripts(@"custom://login.AbCdEfGhIjKlMnOpQrS.zero.firstparty.com/index.html");

    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("thirdparty: custom://login.AbCdEfGhIjKlMnOpQrS.zero.firstparty.com/index.html", [results objectAtIndex:1]);
}

TEST(AdvancedPrivacyProtections, HidePathOnlyWhenNavigationSourceMatchesLinkComponentRule)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"[{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\", \"sourceDomain\": \"source.example\", \"pattern\": \"[A-Za-z0-9]{19}\" }]" };
    auto* urlString = @"custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20";

    auto results = documentURLsSeenByScripts(urlString, true, @"https://www.source.example/page.html");
    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/", [results objectAtIndex:1]);

    results = documentURLsSeenByScripts(urlString, true, @"https://other.example/page.html");
    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20", [results objectAtIndex:1]);
}

TEST(AdvancedPrivacyProtections, HidePathOnlyWhenNavigationSourceSubdomainOrPathMatchesLinkComponentRule)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"[{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\", \"sourceDomain\": \"source.example\", \"sourceSubdomain\": \"mail\", \"sourcePath\": \"/redirect/\", \"pattern\": \"[A-Za-z0-9]{19}\" }]" };
    auto* urlString = @"custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20";

    // As for the document URL, seeing either the source subdomain or the source path is enough.
    auto results = documentURLsSeenByScripts(urlString, true, @"https://mail.source.example/page.html");
    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/", [results objectAtIndex:1]);

    results = documentURLsSeenByScripts(urlString, true, @"https://www.source.example/redirect/page.html");
    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/", [results objectAtIndex:1]);

    results = documentURLsSeenByScripts(urlString, true, @"https://www.source.example/page.html");
    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20", [results objectAtIndex:1]);
}

TEST(AdvancedPrivacyProtections, IgnoreInvalidLinkComponentRules)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"["
        // Wildcard domains are only allowed for query rules.
        "{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"*\", \"pattern\": \"[A-Za-z0-9]{19}\" },"
        // Missing domain.
        "{ \"component\": \"path\", \"key\": \"path[3]\", \"pattern\": \"[A-Za-z0-9]{19}\" },"
        // Empty source constraint, which would otherwise match every source.
        "{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\", \"sourceDomain\": \"\", \"pattern\": \"[A-Za-z0-9]{19}\" },"
        // Malformed source constraint.
        "{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\", \"sourceDomain\": 5, \"pattern\": \"[A-Za-z0-9]{19}\" },"
        // Unknown component.
        "{ \"component\": \"hostname\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\" },"
        // Invalid regular expression.
        "{ \"component\": \"path\", \"key\": \"path[3]\", \"domain\": \"firstparty.com\", \"pattern\": \"[A-Z\" }"
    "]" };

    // Each rule above would hide the path if it were accepted, so none of them may take effect.
    auto results = documentURLsSeenByScripts(@"custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20");

    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("thirdparty: custom://firstparty.com/status/index.html/AbCdEfGhIjKlMnOpQrS/20", [results objectAtIndex:1]);
}

// Returns what a first-party inline script and a third-party script see for document.domain and window.origin, in that order.
static RetainPtr<NSArray<NSString *>> domainsAndOriginsSeenByScripts(NSString *requestURLString, bool enableDocumentURLMutation = true)
{
    auto webView = setUpWebViewForTestingQueryParameterHiding(@"<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "        <script src='custom://thirdparty/script-noop.js'></script>"
        "        <script>"
        "        window.results = [`firstparty: ${document.domain} ${window.origin}`]"
        "        </script>"
        "        <script src='custom://thirdparty/script-origin.js'></script>"
        "    </head>"
        "    <body>Hello world</body>"
        "</html>", requestURLString, @"https://webkit.org", enableDocumentURLMutation);

    return [webView objectByEvaluatingJavaScript:@"window.results"];
}

TEST(AdvancedPrivacyProtections, HideSubdomainsFromDocumentDomainAndWindowOrigin)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"[{ \"component\": \"subdomain\", \"key\": \"subdomain[2]\", \"subdomain\": \"login\", \"domain\": \"firstparty.com\", \"pattern\": \"[A-Za-z0-9]{19}\" }]" };

    auto results = domainsAndOriginsSeenByScripts(@"custom://login.AbCdEfGhIjKlMnOpQrS.zero.firstparty.com/index.html");

    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("firstparty: login.abcdefghijklmnopqrs.zero.firstparty.com custom://login.abcdefghijklmnopqrs.zero.firstparty.com", [results objectAtIndex:0]);
    EXPECT_WK_STREQ("thirdparty: firstparty.com custom://firstparty.com", [results objectAtIndex:1]);
}

TEST(AdvancedPrivacyProtections, DoNotHideSubdomainsFromDocumentDomainAndWindowOriginWhenFeatureIsDisabled)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"[{ \"component\": \"subdomain\", \"key\": \"subdomain[2]\", \"subdomain\": \"login\", \"domain\": \"firstparty.com\", \"pattern\": \"[A-Za-z0-9]{19}\" }]" };

    auto results = domainsAndOriginsSeenByScripts(@"custom://login.AbCdEfGhIjKlMnOpQrS.zero.firstparty.com/index.html", false);

    EXPECT_EQ(2U, [results count]);
    EXPECT_WK_STREQ("firstparty: login.abcdefghijklmnopqrs.zero.firstparty.com custom://login.abcdefghijklmnopqrs.zero.firstparty.com", [results objectAtIndex:0]);
    EXPECT_WK_STREQ("thirdparty: login.abcdefghijklmnopqrs.zero.firstparty.com custom://login.abcdefghijklmnopqrs.zero.firstparty.com", [results objectAtIndex:1]);
}

TEST(AdvancedPrivacyProtections, DocumentDomainSetterUsesRealHost)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };
    DocumentURLMutationDataScope dataScope { @"[{ \"component\": \"subdomain\", \"key\": \"subdomain[2]\", \"subdomain\": \"login\", \"domain\": \"firstparty.com\", \"pattern\": \"[A-Za-z0-9]{19}\" }]" };

    auto webView = setUpWebViewForTestingQueryParameterHiding(@"<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "        <script src='custom://thirdparty/script-noop.js'></script>"
        "        <script>window.results = []</script>"
        "        <script src='custom://thirdparty/script-set-domain.js'></script>"
        "    </head>"
        "    <body>Hello world</body>"
        "</html>", @"custom://login.AbCdEfGhIjKlMnOpQrS.zero.firstparty.com/index.html");

    NSArray<NSString *> *results = [webView objectByEvaluatingJavaScript:@"window.results"];

    // Setting a suffix of the real host succeeds, and the getter still hides the subdomains.
    EXPECT_EQ(1U, results.count);
    EXPECT_WK_STREQ("thirdparty: firstparty.com", results[0]);
}

static constexpr auto documentURLMutationTrackerHost = "consistentqueryparameterfiltering-tracker.internal"_s;
static NSString * const documentURLMutationHidingPageHost = @"login.AbCdEfGhIjKlMnOpQrS.zero.site.example";

// In a frame, each reader script posts its document.referrer to the parent. In a top document, it records its own
// document.referrer, and on every message from the hiding page's iframe, reads that iframe's document.referrer through
// contentWindow.eval. The read runs in a listener dispatched by the event loop, so the reader is the bottom-most script
// on the call stack, as it would be in a script that reads the referrer from its own onload handler.
static String documentURLMutationReaderScript(ASCIILiteral who)
{
    return makeString(
        "if (window.parent !== window)"
        "    parent.postMessage({ who: '"_s, who, "', referrer: document.referrer }, '*');"
        "else {"
        "    (window.ownReports = window.ownReports || {})."_s, who, " = document.referrer;"
        "    addEventListener('message', () => {"
        "        try { (window.evalReports = window.evalReports || {})."_s, who, " = window.frame.contentWindow.eval('document.referrer'); } catch { }"
        "    });"
        "}"_s);
}

static String documentURLMutationReadersMarkup()
{
    return makeString(
        "<script src='https://"_s, documentURLMutationTrackerHost, "/tracker-reader.js'></script>"
        "<script src='https://widget.example/widget-reader.js'></script>"
        "<script>"_s, documentURLMutationReaderScript("firstParty"_s), "</script>"_s);
}

struct DocumentURLMutationReferrers {
    RetainPtr<NSDictionary<NSString *, NSString *>> reportedByFrame; // firstParty, crossSite, tracker
    RetainPtr<NSDictionary<NSString *, NSString *>> readFromHidingPage; // same keys; empty unless the iframe is same-origin
};

// Loads setupURLString, follows a no-referrer link to the hiding page at https://<documentURLMutationHidingPageHost><hidingPagePathAndQuery>,
// which creates an iframe whose src is the JavaScript expression iframeSourceExpression, and collects what each reader sees as document.referrer.
// When iframeSourceExpression is nil, the hiding page instead navigates the tab to https://widget.example/next.html.
// When it's empty, the iframe has no src.
// When clientLoadReferrer is non-nil, the hiding page is loaded by the client, as for a typed URL, instead of by following
// the link; an empty clientLoadReferrer sends no Referer.
static DocumentURLMutationReferrers referrersForDocumentURLMutation(NSString *setupURLString, NSString *hidingPagePathAndQuery, NSString *iframeSourceExpression, NSString *iframeReferrerPolicy = nil, BOOL enableDocumentURLMutation = YES, NSString *clientLoadReferrer = nil)
{
    static constexpr auto javaScriptContentType = "text/javascript"_s;
    bool frameRunsReaders = iframeSourceExpression.length && ![iframeSourceExpression hasPrefix:@"'about:"];
    String hidingPageURL = makeString("https://"_s, String { documentURLMutationHidingPageHost }, String { hidingPagePathAndQuery });

    String hidingPageBody = iframeSourceExpression
        ? makeString(
            "<script>window.frameReports = {}; addEventListener('message', event => { if (event.data.who) window.frameReports[event.data.who] = event.data.referrer; });</script>"_s,
            documentURLMutationReadersMarkup(),
            "<script>window.frame = document.createElement('iframe');"_s,
            iframeReferrerPolicy ? makeString("frame.referrerPolicy = '"_s, String { iframeReferrerPolicy }, "';"_s) : emptyString(),
            iframeSourceExpression.length ? makeString("frame.src = "_s, String { iframeSourceExpression }, ";"_s) : emptyString(),
            "document.documentElement.appendChild(frame);"_s,
            // Readers in the hiding page read the iframe's referrer on every message. For iframes that run no readers, post one here.
            // Iframes that do run readers navigate away from their initial about:blank document, so don't read that one too early.
            frameRunsReaders ? emptyString() : "postMessage({ }, '*');"_s,
            "</script>"_s)
        : makeString(documentURLMutationReadersMarkup(), "<a id='next' href='https://widget.example/next.html'>Next</a>"_s);

    HTTPServer server({
        { "/source.html"_s, { makeString("<a referrerpolicy='no-referrer' href='"_s, hidingPageURL, "'>Link</a>"_s) } },
        { String { hidingPagePathAndQuery }, { hidingPageBody } },
        { "/?x"_s, { documentURLMutationReadersMarkup() } },
        { "/next.html"_s, { documentURLMutationReadersMarkup() } },
        { "/tracker-reader.js"_s, { { { "Content-Type"_s, javaScriptContentType } }, documentURLMutationReaderScript("tracker"_s) } },
        { "/widget-reader.js"_s, { { { "Content-Type"_s, javaScriptContentType } }, documentURLMutationReaderScript("crossSite"_s) } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPSProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPSProxyPort: @(server.port())
    }];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration]);
    dataStore.get()._resourceLoadStatisticsEnabled = YES;

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:dataStore.get()];
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"ConsistentQueryParameterFilteringQuirkEnabled"])
            [[configuration preferences] _setEnabled:YES forFeature:feature];
        else if ([feature.key isEqualToString:@"DocumentURLMutationByDefaultEnabled"])
            [[configuration preferences] _setEnabled:enableDocumentURLMutation forFeature:feature];
    }

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:setupURLString]]];
    [navigationDelegate waitForDidFinishNavigation];
    if (clientLoadReferrer) {
        RetainPtr request = adoptNS([[NSMutableURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:hidingPageURL.createNSString().get()]).get()]);
        if (clientLoadReferrer.length)
            [request setValue:clientLoadReferrer forHTTPHeaderField:@"Referer"];
        [webView loadRequest:request.get()];
    } else
        [webView evaluateJavaScript:@"document.querySelector('a').click()" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    if (!iframeSourceExpression) {
        [webView evaluateJavaScript:@"document.getElementById('next').click()" completionHandler:nil];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ("widget.example", [webView URL].host);
        return { [webView objectByEvaluatingJavaScript:@"window.ownReports"], @{ } };
    }

    // about:blank and src-less iframes run no readers, so wait for the hiding page's readers instead.
    NSDictionary *reports = [webView objectByCallingAsyncFunction:frameRunsReaders
        ? @"await new Promise(resolve => { const check = () => Object.keys(window.frameReports).length == 3 ? resolve() : setTimeout(check, 10); check(); }); return window.frameReports;"
        : @"await new Promise(resolve => { const check = () => Object.keys(window.evalReports || { }).length == 3 ? resolve() : setTimeout(check, 10); check(); }); return { };"
        withArguments:nil];

    // contentWindow.eval only works when the iframe is same-origin with the hiding page; otherwise this is empty.
    NSDictionary *readFromHidingPage = [webView objectByEvaluatingJavaScript:@"window.evalReports || { }"];
    return { reports, readFromHidingPage };
}

static NSString * const subdomainRuleRestrictedToStatusPath = @"[{ \"component\": \"subdomain\", \"key\": \"subdomain[2]\", \"subdomain\": \"login\", \"domain\": \"site.example\", \"path\": \"/status/\", \"pattern\": \"[A-Za-z0-9]{19}\" }]";
static NSString * const pathRuleForStatusPage = @"[{ \"component\": \"path\", \"key\": \"path[2]\", \"domain\": \"site.example\", \"path\": \"/status/\", \"pattern\": \"page\\\\.html\" }]";

TEST(AdvancedPrivacyProtections, HideSubdomainsFromReferrerOfSameSiteIframe)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { subdomainRuleRestrictedToStatusPath };

    // A hidden script sees location.origin as https://site.example, so `location.origin + '/?x'` gives it a same-site, cross-origin iframe.
    // The iframe is created by the hiding page's first-party script here, which sees the real origin, so spell out that URL.
    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/status/page.html", @"'https://site.example/?x'");

    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", referrers.reportedByFrame.get()[@"firstParty"]);
    EXPECT_WK_STREQ("https://site.example/", referrers.reportedByFrame.get()[@"crossSite"]);
    EXPECT_WK_STREQ("https://site.example/", referrers.reportedByFrame.get()[@"tracker"]);
    EXPECT_EQ(0U, [referrers.readFromHidingPage count]);
}

TEST(AdvancedPrivacyProtections, HidePathFromReferrerOfSameOriginIframe)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { pathRuleForStatusPage };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/status/page.html", @"'/?x'");

    for (NSDictionary *seen in @[ referrers.reportedByFrame.get(), referrers.readFromHidingPage.get() ]) {
        EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", seen[@"firstParty"]);
        EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", seen[@"crossSite"]);
        EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", seen[@"tracker"]);
    }
}

static NSString * const pathRuleForStatusPageFromMediumLevelSource = @"[{ \"component\": \"path\", \"key\": \"path[2]\", \"domain\": \"site.example\", \"path\": \"/status/\", \"sourceDomain\": \"consistentqueryparameterfiltering-medium.internal\", \"pattern\": \"page\\\\.html\" }]";
static NSString * const pathRuleForStatusPageFromOtherSource = @"[{ \"component\": \"path\", \"key\": \"path[2]\", \"domain\": \"site.example\", \"path\": \"/status/\", \"sourceDomain\": \"other.example\", \"pattern\": \"page\\\\.html\" }]";

// The link is no-referrer, so the hiding page only knows its source from the requester of the navigation.
TEST(AdvancedPrivacyProtections, HidePathWhenLinkClickSourceMatchesLinkComponentRule)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { pathRuleForStatusPageFromMediumLevelSource };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/status/page.html", @"'/?x'");

    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.reportedByFrame.get()[@"firstParty"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", referrers.reportedByFrame.get()[@"crossSite"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", referrers.reportedByFrame.get()[@"tracker"]);
}

TEST(AdvancedPrivacyProtections, DoNotHidePathWhenLinkClickSourceDoesNotMatchLinkComponentRule)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { pathRuleForStatusPageFromOtherSource };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/status/page.html", @"'/?x'");

    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.reportedByFrame.get()[@"crossSite"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.reportedByFrame.get()[@"tracker"]);
}

// A typed URL is credited to its Referer, not to the page the tab was showing, even though the cross-site load switches
// web processes. Crediting the previous page (medium level, and the rule's source domain) would hide the path from
// cross-site and tracking scripts; the Referer is on the low level and doesn't match the rule, so nothing is hidden.
TEST(AdvancedPrivacyProtections, DoNotCreditTypedURLToPreviousPageForLinkComponentRule)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { pathRuleForStatusPageFromMediumLevelSource };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/status/page.html", @"'/?x'", nil, YES, @"https://consistentqueryparameterfiltering-low.internal/");

    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.reportedByFrame.get()[@"crossSite"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.reportedByFrame.get()[@"tracker"]);
}

TEST(AdvancedPrivacyProtections, CreditTypedURLToRefererForLinkComponentRule)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { pathRuleForStatusPageFromMediumLevelSource };

    // The previous page is on a domain with no consistency level, so only the Referer can make the path hidden.
    auto referrers = referrersForDocumentURLMutation(@"https://www.source.example/source.html", @"/status/page.html", @"'/?x'", nil, YES, @"https://consistentqueryparameterfiltering-medium.internal/");

    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", referrers.reportedByFrame.get()[@"crossSite"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", referrers.reportedByFrame.get()[@"tracker"]);
}

// The previous page doesn't count as the source of a typed URL for consistent query parameter filtering either, so a typed
// URL without a Referer gets no consistency level, and nothing is hidden.
TEST(AdvancedPrivacyProtections, DoNotApplyConsistencyLevelOfPreviousPageToTypedURL)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { pathRuleForStatusPage };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/status/page.html", @"'/?x'", nil, YES, @"");

    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.reportedByFrame.get()[@"crossSite"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.reportedByFrame.get()[@"tracker"]);
}

TEST(AdvancedPrivacyProtections, HideSubdomainsFromReferrerWithUnsafeURLPolicy)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { subdomainRuleRestrictedToStatusPath };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/status/page.html", @"'/?x'", @"unsafe-url");

    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.reportedByFrame.get()[@"firstParty"]);
    EXPECT_WK_STREQ("https://site.example/status/page.html", referrers.reportedByFrame.get()[@"crossSite"]);
    EXPECT_WK_STREQ("https://site.example/status/page.html", referrers.readFromHidingPage.get()[@"crossSite"]);
}

TEST(AdvancedPrivacyProtections, HideReferrerFromAllScriptsWithHighLevel)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { pathRuleForStatusPage };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering.internal/source.html", @"/status/page.html", @"'/?x'");

    for (NSString *who in @[ @"firstParty", @"crossSite", @"tracker" ])
        EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", referrers.reportedByFrame.get()[who]);
}

TEST(AdvancedPrivacyProtections, HideReferrerFromTrackingScriptsOnlyWithLowLevel)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { pathRuleForStatusPage };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-low.internal/source.html", @"/status/page.html", @"'/?x'");

    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.reportedByFrame.get()[@"firstParty"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.reportedByFrame.get()[@"crossSite"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", referrers.reportedByFrame.get()[@"tracker"]);
}

TEST(AdvancedPrivacyProtections, ReferrerMirrorsAllowedQueryParameters)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { @"[]" };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/page.html?hello=123", @"'/?x'");

    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/page.html?hello=123", referrers.reportedByFrame.get()[@"firstParty"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/page.html", referrers.reportedByFrame.get()[@"crossSite"]);
}

// The allowed query parameters still hide "hello" from document.URL for the cross-site script, but with link component
// hiding disabled, document.referrer must behave as it did before document URL mutation covered it.
TEST(AdvancedPrivacyProtections, DoNotHideQueryParametersFromReferrerWhenFeatureIsDisabled)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { @"[]" };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/page.html?hello=123", @"'/?x'", nil, NO);

    for (NSString *who in @[ @"firstParty", @"crossSite", @"tracker" ])
        EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/page.html?hello=123", referrers.reportedByFrame.get()[who]);
}

TEST(AdvancedPrivacyProtections, DoNotHideLinkComponentsFromReferrerWhenFeatureIsDisabled)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { pathRuleForStatusPage };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/status/page.html", @"'/?x'", nil, NO);

    for (NSString *who in @[ @"firstParty", @"crossSite", @"tracker" ])
        EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.reportedByFrame.get()[who]);
}

TEST(AdvancedPrivacyProtections, HideSubdomainsFromCrossSiteNavigationReferrer)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { subdomainRuleRestrictedToStatusPath };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/status/page.html", nil);

    EXPECT_EQ(3U, [referrers.reportedByFrame count]);
    EXPECT_WK_STREQ("https://site.example/", referrers.reportedByFrame.get()[@"firstParty"]);
    EXPECT_WK_STREQ("https://site.example/", referrers.reportedByFrame.get()[@"crossSite"]);

    // With tracking prevention on, every navigation gets script tracking privacy protections, which already hide
    // a cross-site referrer from known tracking scripts entirely.
    EXPECT_WK_STREQ("", referrers.reportedByFrame.get()[@"tracker"]);
}

// about:blank iframes, with or without a src, get the creator's full URL as their referrer.
TEST(AdvancedPrivacyProtections, HidePathFromReferrerOfAboutBlankIframe)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { pathRuleForStatusPage };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/status/page.html", @"'about:blank'");

    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.readFromHidingPage.get()[@"firstParty"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", referrers.readFromHidingPage.get()[@"crossSite"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", referrers.readFromHidingPage.get()[@"tracker"]);
}

TEST(AdvancedPrivacyProtections, HidePathFromReferrerOfIframeWithoutSrc)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    DocumentURLMutationDataScope dataScope { pathRuleForStatusPage };

    auto referrers = referrersForDocumentURLMutation(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"/status/page.html", @"");

    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/status/page.html", referrers.readFromHidingPage.get()[@"firstParty"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", referrers.readFromHidingPage.get()[@"crossSite"]);
    EXPECT_WK_STREQ("https://login.abcdefghijklmnopqrs.zero.site.example/", referrers.readFromHidingPage.get()[@"tracker"]);
}

TEST(AdvancedPrivacyProtections, DoNotBlockFirstPartyPartitionedCookiesFromTrackerDomain)
{
    auto webView = setUpWebViewForTestingTrackerDomainBlocking("<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "    <script>"
        "        window.result = '';"
        "        window.receivedMessage = 'no';"
        "        window.addEventListener('message', (e) => {"
        "            window.result = e.data;"
        "            window.receivedMessage = 'yes';"
        "        });"
        "    </script>"
        "    </head>"
        "    <body>"
        "    <iframe sandbox=\"allow-scripts allow-same-origin\" src=\"https://tracker.example/subframe\">"
        "    </body>"
        "</html>"_s,

        "<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "        <script>"
        "        document.cookie = `test=value;Secure;SameSite=None;Partitioned`;"
        "        window.top.postMessage(document.cookie, '*');"
        "        </script>"
        "    </head>"
        "    <body>Hello world</body>"
        "</html>"_s,

        @"https://tracker.example/");

    NSString *receivedMessage = [webView objectByEvaluatingJavaScript:@"window.receivedMessage"];
    while ([receivedMessage isEqualToString:@"no"]) {
        TestWebKitAPI::Util::spinRunLoop(5000);
        receivedMessage = [webView objectByEvaluatingJavaScript:@"window.receivedMessage"];
    }

    NSString *result = [webView objectByEvaluatingJavaScript:@"window.result"];

    EXPECT_WK_STREQ(@"yes", receivedMessage);

    EXPECT_NE(0U, result.length);
    EXPECT_WK_STREQ(@"test=value", result);
}

TEST(AdvancedPrivacyProtections, DoNotBlockThirdPartyPartitionedCookiesFromSameSiteDomain)
{
    auto webView = setUpWebViewForTestingTrackerDomainBlocking("<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "    <script>"
        "        window.result = '';"
        "        window.receivedMessage = 'no';"
        "        window.addEventListener('message', (e) => {"
        "            window.result = e.data;"
        "            window.receivedMessage = 'yes';"
        "        });"
        "    </script>"
        "    </head>"
        "    <body>"
        "    <iframe sandbox=\"allow-scripts allow-same-origin\" src=\"https://subdomain.website.example/subframe\">"
        "    </body>"
        "</html>"_s,

        "<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "        <script>"
        "        document.cookie = `test=value;Secure;SameSite=None;Partitioned`;"
        "        window.top.postMessage(document.cookie, '*');"
        "        </script>"
        "    </head>"
        "    <body>Hello world</body>"
        "</html>"_s,

        @"https://website.example/");

    NSString *receivedMessage = [webView objectByEvaluatingJavaScript:@"window.receivedMessage"];
    while ([receivedMessage isEqualToString:@"no"]) {
        TestWebKitAPI::Util::spinRunLoop(5000);
        receivedMessage = [webView objectByEvaluatingJavaScript:@"window.receivedMessage"];
    }

    NSString *result = [webView objectByEvaluatingJavaScript:@"window.result"];

    EXPECT_WK_STREQ(@"yes", receivedMessage);
    EXPECT_NE(0U, result.length);
    EXPECT_WK_STREQ(@"test=value", result);
}

#if ENABLE(OPT_IN_PARTITIONED_COOKIES)
TEST(AdvancedPrivacyProtections, DoNotBlockThirdPartyPartitionedCookies)
{
    auto webView = setUpWebViewForTestingTrackerDomainBlocking("<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "    <script>"
        "        window.result = '';"
        "        window.receivedMessage = 'no';"
        "        window.addEventListener('message', (e) => {"
        "            window.result = e.data;"
        "            window.receivedMessage = 'yes';"
        "        });"
        "    </script>"
        "    </head>"
        "    <body>"
        "    <iframe sandbox=\"allow-scripts allow-same-origin\" src=\"https://websiteB.example/subframe\">"
        "    </body>"
        "</html>"_s,

        "<!DOCTYPE html>"
        "<html>"
        "    <head>"
        "        <script>"
        "        document.cookie = `test=value;Secure;SameSite=None;Partitioned`;"
        "        window.parent.postMessage(document.cookie, '*');"
        "        </script>"
        "    </head>"
        "    <body>Hello world</body>"
        "</html>"_s,

        @"https://website.example/");

    NSString *receivedMessage = [webView objectByEvaluatingJavaScript:@"window.receivedMessage"];
    while ([receivedMessage isEqualToString:@"no"]) {
        TestWebKitAPI::Util::spinRunLoop(5000);
        receivedMessage = [webView objectByEvaluatingJavaScript:@"window.receivedMessage"];
    }

    NSString *result = [webView objectByEvaluatingJavaScript:@"window.result"];

    EXPECT_WK_STREQ(@"yes", receivedMessage);
    EXPECT_NE(0U, result.length);
    EXPECT_WK_STREQ(@"test=value", result);
}
#endif

TEST(AdvancedPrivacyProtections, LinkPreconnectUsesEnhancedPrivacy)
{
    auto createMarkupString = [](unsigned serverPort) {
        return makeString("<!DOCTYPE html>"
            "<html>"
            "    <head>"
            "        <link rel='preconnect' href='http://127.0.0.1:"_s, serverPort, "/'>"
            "    </head>"
            "    <body>Hello world</body>"
            "</html>"_s);
    };

    HTTPServer server { { }, HTTPServer::Protocol::Http };
    server.addResponse("/index.html"_s, { createMarkupString(server.port()) });

    auto webView = createWebViewWithAdvancedPrivacyProtections(YES, nil, WKWebsiteDataStore.defaultDataStore);
    RetainPtr request = adoptNS([[NSMutableURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:adoptNS([[NSString alloc] initWithFormat:@"http://localhost:%u/index.html", server.port()]).get()]).get()]);
    request.get()._useEnhancedPrivacyMode = YES;
    [webView synchronouslyLoadRequest:request.get()];

    do {
        Util::runFor(10_ms);
    } while (server.totalConnections() < 2);

#if PLATFORM(MAC)
    auto logMessages = [webView collectLogsForNewConnections];
#if CPU(X86_64)
    EXPECT_EQ([logMessages count], 0U);
#else
    // The navigation itself does not preconnect when the request uses enhanced privacy mode.
    EXPECT_EQ([logMessages count], 2U);
#endif
    for (NSString *message : logMessages)
        EXPECT_TRUE([message containsString:@"enhanced privacy"]);
#endif
}

static size_t connectionCountForCancelledNavigationPreconnect(bool useEnhancedPrivacyMode)
{
    size_t connectionCount = 0;
    HTTPServer server([&](Connection connection) {
        ++connectionCount;
        connection.receiveHTTPRequest([](Vector<char>&&) { });
    });

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600)]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    // Cancel the navigation so that only the preconnect is sent, not the actual HTTP request.
    bool didCallDecisionHandler = false;
    [navigationDelegate setDecidePolicyForNavigationAction:[&](WKNavigationAction *, void (^decisionHandler)(WKNavigationActionPolicy)) {
        didCallDecisionHandler = true;
        decisionHandler(WKNavigationActionPolicyCancel);
    }];

    RetainPtr request = adoptNS([server.request() mutableCopy]);
    if (useEnhancedPrivacyMode)
        [request _setUseEnhancedPrivacyMode:YES];
    [webView loadRequest:request.get()];
    Util::run(&didCallDecisionHandler);

    // Give the preconnect some additional time to reach the server before checking.
    Util::spinRunLoop(10);
    return connectionCount;
}

TEST(AdvancedPrivacyProtections, NavigationPreconnectSkippedForEnhancedPrivacy)
{
    EXPECT_EQ(connectionCountForCancelledNavigationPreconnect(true), 0U);
}

TEST(AdvancedPrivacyProtections, NavigationPreconnectHappensWithoutEnhancedPrivacy)
{
    // EXPECT_GE rather than EXPECT_EQ due to heuristics like ENABLE_ADDITIONAL_PRECONNECT_ON_HTTP_1X.
    EXPECT_GE(connectionCountForCancelledNavigationPreconnect(false), 1U);
}

static NSURL *nonexistentDownloadDestination()
{
    NSURL *directory = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"AdvancedPrivacyProtectionsDownload"] isDirectory:YES];
    [NSFileManager.defaultManager createDirectoryAtURL:directory withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *file = [directory URLByAppendingPathComponent:@"example.txt"];
    [NSFileManager.defaultManager removeItemAtURL:file error:nil];
    return file;
}

static HTTPServer redirectingAttachmentServer()
{
    return HTTPServer({
        { "/"_s, { 301, { { "Location"_s, "/example.txt"_s } } } },
        { "/example.txt"_s, HTTPResponse { { { "Content-Disposition"_s, "attachment; filename=\"example.txt\""_s } }, "download contents"_s } },
    });
}

struct ObservedRedirectFlags {
    bool sawRedirect { false };
    bool usedEnhancedPrivacy { false };
    bool failedClosed { false };
};

// The redirected request is created by CFNetwork in the network process after
// NetworkDataTaskCocoa applies the privacy flags, and NetworkLoad hands it to the client before
// updateFromDelegatePreservingOldProperties runs, so it is the only request the UI process ever
// sees carrying the flags the network process actually applied.
static RetainPtr<TestDownloadDelegate> downloadDelegateObservingRedirect(ObservedRedirectFlags* observed)
{
    RetainPtr delegate = adoptNS([TestDownloadDelegate new]);
    delegate.get().willPerformHTTPRedirection = ^(WKDownload *, NSHTTPURLResponse *, NSURLRequest *redirectRequest, void (^completionHandler)(WKDownloadRedirectPolicy)) {
        observed->sawRedirect = true;
        observed->usedEnhancedPrivacy = redirectRequest._useEnhancedPrivacyMode;
        observed->failedClosed = redirectRequest._privacyProxyFailClosed;
        completionHandler(WKDownloadRedirectPolicyAllow);
    };
    delegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        completionHandler(nonexistentDownloadDestination());
    };
    return delegate;
}

// _privacyProxyFailClosed has no WebCore::ResourceRequest mirror bit, so it can only reach the
// network process by way of NetworkLoadParameters::advancedPrivacyProtections.
static RetainPtr<TestWKWebView> webViewWithFailClosedPrivacyProtections()
{
    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setNetworkConnectionIntegrityPolicy:_WKWebsiteNetworkConnectionIntegrityPolicyEnabled | _WKWebsiteNetworkConnectionIntegrityPolicyRequestValidation | _WKWebsiteNetworkConnectionIntegrityPolicyFailClosedForAllHosts];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:WKWebsiteDataStore.nonPersistentDataStore];
    [configuration setDefaultWebpagePreferences:preferences.get()];
    return adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
}

TEST(AdvancedPrivacyProtections, DownloadRedirectPreservesPrivacyFlagsFromRequest)
{
    auto server = redirectingAttachmentServer();
    RetainPtr webView = adoptNS([WKWebView new]);

    RetainPtr request = adoptNS([[NSMutableURLRequest alloc] initWithURL:server.request().URL]);
    request.get()._useEnhancedPrivacyMode = YES;
    request.get()._privacyProxyFailClosed = YES;

    ObservedRedirectFlags observed;
    RetainPtr delegate = downloadDelegateObservingRedirect(&observed);

    [webView startDownloadUsingRequest:request.get() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
    }];
    [delegate waitForDownloadDidFinish];

    EXPECT_TRUE(observed.sawRedirect);
    EXPECT_TRUE(observed.usedEnhancedPrivacy);
    EXPECT_TRUE(observed.failedClosed);
}

TEST(AdvancedPrivacyProtections, DownloadStartedFromRequestInheritsPrivacyFlagsFromPage)
{
    HTTPServer pageServer({ { "/index.html"_s, { "<body>hello</body>"_s } } });
    auto downloadServer = redirectingAttachmentServer();

    auto webView = webViewWithFailClosedPrivacyProtections();
    [webView synchronouslyLoadRequest:pageServer.request("/index.html"_s)];

    ObservedRedirectFlags observed;
    RetainPtr delegate = downloadDelegateObservingRedirect(&observed);

    [webView startDownloadUsingRequest:downloadServer.request() completionHandler:^(WKDownload *download) {
        download.delegate = delegate.get();
    }];
    [delegate waitForDownloadDidFinish];

    EXPECT_TRUE(observed.sawRedirect);
    EXPECT_TRUE(observed.usedEnhancedPrivacy);
    EXPECT_TRUE(observed.failedClosed);
}

TEST(AdvancedPrivacyProtections, PolicyDecisionDownloadInheritsPrivacyFlagsFromPage)
{
    HTTPServer pageServer({ { "/index.html"_s, { "<body>hello</body>"_s } } });
    auto downloadServer = redirectingAttachmentServer();

    auto webView = webViewWithFailClosedPrivacyProtections();
    [webView synchronouslyLoadRequest:pageServer.request("/index.html"_s)];

    ObservedRedirectFlags observed;
    RetainPtr delegate = downloadDelegateObservingRedirect(&observed);
    delegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *, void (^decisionHandler)(WKNavigationActionPolicy)) {
        decisionHandler(WKNavigationActionPolicyDownload);
    };
    delegate.get().navigationActionDidBecomeDownload = ^(WKWebView *, WKNavigationAction *, WKDownload *download) {
        download.delegate = delegate.get();
    };
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:downloadServer.request()];
    [delegate waitForDownloadDidFinish];

    EXPECT_TRUE(observed.sawRedirect);
    EXPECT_TRUE(observed.usedEnhancedPrivacy);
    EXPECT_TRUE(observed.failedClosed);
}

// The preconnect the network process issues on a navigation's behalf must carry that navigation's
// advanced privacy protections. NetworkProcess::preconnectTo used to default-construct its
// NetworkLoadParameters, so the preconnect reached the wire with an empty protection set and none of
// the per-request privacy SPI applied to it.
//
// Unlike LinkPreconnectUsesEnhancedPrivacy above, this deliberately does not set
// _useEnhancedPrivacyMode on the navigation's NSURLRequest: that flag survives from the request into
// the preconnect on its own, which would mask the bug. Here the only thing that can mark the
// preconnect is the protection set propagated through NetworkLoadParameters.
TEST(AdvancedPrivacyProtections, NavigationPreconnectUsesEnhancedPrivacy)
{
    HTTPServer server { { { "/index.html"_s, { "<!DOCTYPE html><body>Hello world</body>"_s } } } };

    auto webView = createWebViewWithAdvancedPrivacyProtections(YES, nil, WKWebsiteDataStore.defaultDataStore);
    [webView synchronouslyLoadRequest:server.request("/index.html"_s)];

    do {
        Util::runFor(10_ms);
    } while (!server.totalConnections());

#if PLATFORM(MAC)
    auto logMessages = [webView collectLogsForNewConnections];
    EXPECT_GT([logMessages count], 0U);
    for (NSString *message : logMessages)
        EXPECT_TRUE([message containsString:@"enhanced privacy"]);
#endif
}

// Same requirement for the -[WKWebView _preconnectToServer:] entry point into
// NetworkProcess::preconnectTo. The page's protections are only populated once a navigation has
// committed website policies, so navigate first.
TEST(AdvancedPrivacyProtections, PreconnectToServerUsesEnhancedPrivacy)
{
    HTTPServer navigationServer { { { "/index.html"_s, { "<!DOCTYPE html><body>Hello world"_s } } } };
    HTTPServer preconnectServer { { { "/"_s, { "hello"_s } } } };

    auto webView = createWebViewWithAdvancedPrivacyProtections(YES, nil, WKWebsiteDataStore.defaultDataStore);
    [webView synchronouslyLoadRequest:navigationServer.request("/index.html"_s)];

    [webView _preconnectToServer:preconnectServer.request().URL];

    do {
        Util::runFor(10_ms);
    } while (!preconnectServer.totalConnections());

#if PLATFORM(MAC)
    auto logMessages = [webView collectLogsForNewConnections];
    EXPECT_GT([logMessages count], 0U);
    for (NSString *message : logMessages)
        EXPECT_TRUE([message containsString:@"enhanced privacy"]);
#endif
}

#endif // HAVE(SYSTEM_SUPPORT_FOR_ADVANCED_PRIVACY_PROTECTIONS)

static RetainPtr<TestWKWebView> webViewAfterCrossSiteNavigationWithReducedPrivacy(NSString *initialURLString, bool withRedirect = false)
{
    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setNetworkConnectionIntegrityPolicy:_WKWebsiteNetworkConnectionIntegrityPolicyNone];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setDefaultWebpagePreferences:preferences.get()];

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:initialURLString]).get()]).get()];
    [navigationDelegate waitForDidFinishNavigation];

    [navigationDelegate setDecidePolicyForNavigationActionWithPreferences:[&](WKNavigationAction *action, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        [preferences _setNetworkConnectionIntegrityPolicy:_WKWebsiteNetworkConnectionIntegrityPolicyEnabled | _WKWebsiteNetworkConnectionIntegrityPolicySanitizeLookalikeCharacters | _WKWebsiteNetworkConnectionIntegrityPolicyEnhancedTelemetry];
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    }];

    [webView evaluateJavaScript:@"document.querySelector('a').click()" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    if (withRedirect)
        [navigationDelegate waitForDidFinishNavigation];

    return webView;
}

TEST(AdvancedPrivacyProtections, DoNotHideReferrerAfterReducingPrivacyProtections)
{
    HTTPServer server({
        { "/index2.html"_s, { "<script>window.result = document.referrer;</script>"_s } },
    }, HTTPServer::Protocol::Http);

    server.addResponse("/index1.html"_s, { makeString("<a href='http://127.0.0.1:"_s, server.port(), "/index2.html'>Link</a>"_s) });

    auto webView = webViewAfterCrossSiteNavigationWithReducedPrivacy(makeString("http://localhost:"_s, server.port(), "/index1.html"_s).createNSString().get());

    NSString *result = [webView objectByEvaluatingJavaScript:@"window.result"];
    NSString *expectedReferrer = [NSString stringWithFormat:@"http://localhost:%d/", server.port()];
    EXPECT_WK_STREQ(expectedReferrer, result);
}

TEST(AdvancedPrivacyProtections, DoNotHideReferrerAfterReducingPrivacyProtectionsWithJSRedirect)
{
    HTTPServer server({
        { "/destination.html"_s, { "<script>window.result = document.referrer;</script>"_s } },
    }, HTTPServer::Protocol::Http);

    server.addResponse("/source.html"_s, { makeString("<a href='http://127.0.0.1:"_s, server.port(), "/redirect.html'>Link</a>"_s) });
    server.addResponse("/redirect.html"_s, { makeString("<script>window.location = 'http://localhost:"_s, server.port(), "/destination.html';</script>"_s) });

    auto webView = webViewAfterCrossSiteNavigationWithReducedPrivacy(makeString("http://localhost:"_s, server.port(), "/source.html"_s).createNSString().get(), true);

    NSString *result = [webView objectByEvaluatingJavaScript:@"window.result"];
    NSString *expectedReferrer = [NSString stringWithFormat:@"http://127.0.0.1:%d/", server.port()];
    EXPECT_WK_STREQ(expectedReferrer, result);
}

TEST(AdvancedPrivacyProtections, DoNotHideReferrerAfterReducingPrivacyProtectionsWithHTTPRedirect)
{
    HTTPServer server({
        { "/destination.html"_s, { "<script>window.result = document.referrer;</script>"_s } },
    }, HTTPServer::Protocol::Http);

    server.addResponse("/source.html"_s, { makeString("<a href='http://127.0.0.1:"_s, server.port(), "/redirect'>Link</a>"_s) });
    server.addResponse("/redirect"_s, { 302, {{"Location"_s, makeString("http://localhost:"_s, server.port(), "/destination.html"_s) }}, "redirecting..."_s });

    auto webView = webViewAfterCrossSiteNavigationWithReducedPrivacy(makeString("http://localhost:"_s, server.port(), "/source.html"_s).createNSString().get());

    NSString *result = [webView objectByEvaluatingJavaScript:@"window.result"];
    NSString *expectedReferrer = [NSString stringWithFormat:@"http://localhost:%d/", server.port()];
    EXPECT_WK_STREQ(expectedReferrer, result);
}

TEST(AdvancedPrivacyProtections, ConsistentlyFilterQueryParametersOnSource)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };

    HTTPServer server({
        { "/source.html"_s,      { "<a href='https://site.example/destination.html?foo=123'>Link</a>"_s } },
        { "/destination.html"_s, { "<script>window.result = location.href;</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPSProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPSProxyPort: @(server.port())
    }];

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);

    RetainPtr webView = createWebViewLinkDecorationFiltering(YES, dataStore.get());

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [navigationDelegate allowAnyTLSCertificate];

    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:@"https://consistentQueryParameterFiltering.internal/source.html"]).get()]).get()];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.querySelector('a').click()" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    NSString *result = [webView objectByEvaluatingJavaScript:@"window.result"];
    NSString *expectedDestination = @"https://site.example/destination.html";
    EXPECT_WK_STREQ(expectedDestination, webView.get().URL.absoluteString);
    EXPECT_WK_STREQ(expectedDestination, result);
}

TEST(AdvancedPrivacyProtections, ConsistentlyFilterQueryParametersOnSourceAfterRedirect)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };

    HTTPServer server({
        { "/source.html"_s,      { "<a href='https://consistentQueryParameterFiltering.internal/bounce.html'>Link</a>"_s } },
        { "/bounce.html"_s,      { 302, {{"Location"_s, "https://site.example/destination.html?foo=123"_s }}, "redirecting..."_s } },
        { "/destination.html"_s, { "<script>window.result = location.href;</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPSProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPSProxyPort: @(server.port())
    }];

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);

    RetainPtr webView = createWebViewLinkDecorationFiltering(YES, dataStore.get());

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [navigationDelegate allowAnyTLSCertificate];

    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:@"https://consistentQueryParameterFiltering.internal/source.html"]).get()]).get()];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.querySelector('a').click()" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    NSString *result = [webView objectByEvaluatingJavaScript:@"window.result"];
    NSString *expectedDestination = @"https://site.example/destination.html";
    EXPECT_WK_STREQ(expectedDestination, webView.get().URL.absoluteString);
    EXPECT_WK_STREQ(expectedDestination, result);
}

TEST(AdvancedPrivacyProtections, ConsistentlyFilterQueryParametersOnDestination)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };

    HTTPServer server({
        { "/source.html"_s,      { "<a href='https://consistentQueryParameterFiltering.internal/destination.html?foo=123'>Link</a>"_s } },
        { "/destination.html"_s, { "<script>window.result = location.href;</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPSProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPSProxyPort: @(server.port())
    }];

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);

    RetainPtr webView = createWebViewLinkDecorationFiltering(YES, dataStore.get());

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [navigationDelegate allowAnyTLSCertificate];

    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:@"https://site.example/source.html"]).get()]).get()];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.querySelector('a').click()" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    NSString *result = [webView objectByEvaluatingJavaScript:@"window.result"];
    NSString *expectedDestination = @"https://consistentqueryparameterfiltering.internal/destination.html";
    EXPECT_WK_STREQ(expectedDestination, webView.get().URL.absoluteString);
    EXPECT_WK_STREQ(expectedDestination, result);
}

struct ConsistentQueryParameterFilteringNavigationResult {
    RetainPtr<NSString> webViewURL;
    RetainPtr<NSString> firstPartyScriptURL;
    RetainPtr<NSString> crossSiteScriptURL;
    RetainPtr<NSString> trackingScriptURL;
};

// Scripts from this host are treated as known tracking scripts, so they are marked as tainted when they load.
static constexpr auto consistentQueryParameterFilteringTrackingScriptURL = "https://consistentqueryparameterfiltering-tracker.internal/tracker.js"_s;

// When filterNavigations is NO, neither link decoration filtering nor its by-default setting is enabled, so navigations
// are not filtered and the consistent filtering level only affects what scripts can read through document.URL.
enum class BrowsingMode : bool { Regular, Private };

static RetainPtr<WKWebView> createWebViewForConsistentQueryParameterFiltering(HTTPServer& server, RetainPtr<TestNavigationDelegate>& navigationDelegate, BOOL filterNavigations = YES, BrowsingMode browsingMode = BrowsingMode::Private)
{
    // WebCore treats a non-persistent (ephemeral) session as Private Browsing.
    RetainPtr storeConfiguration = browsingMode == BrowsingMode::Private
        ? adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration])
        : adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPSProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPSProxyPort: @(server.port())
    }];

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);

    RetainPtr webView = filterNavigations
        ? createWebViewLinkDecorationFiltering(YES, dataStore.get())
        : createWebViewWithAdvancedPrivacyProtections(NO, { }, dataStore.get(), YES, NO, YES);

    navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [navigationDelegate allowAnyTLSCertificate];

    return webView;
}

// Loads sourceURLString, clicks a no-referrer link to linkURLString, and reports the committed URL and the URL exposed to
// a first-party script, a cross-site script, and a known tracking script on the destination page.
static ConsistentQueryParameterFilteringNavigationResult navigateWithConsistentQueryParameterFiltering(NSString *sourceURLString, NSString *linkURLString, BOOL filterNavigations = YES, BrowsingMode browsingMode = BrowsingMode::Private)
{
    static constexpr auto javaScriptContentType = "text/javascript"_s;
    static constexpr auto destinationPath = "/destination.html"_s;
    auto destinationResponse = [] -> HTTPResponse {
        return { makeString(
            "<script src='"_s, consistentQueryParameterFilteringTrackingScriptURL, "'></script>"_s
            "<script src='https://widget.example/widget.js'></script>"_s
            "<script>window.firstPartyScriptURL = document.URL;</script>"_s) };
    };

    HTTPServer server({
        { "/source.html"_s,      { makeString("<a referrerpolicy='no-referrer' href='"_s, String { linkURLString }, "'>Link</a>"_s) } },
        { destinationPath,       destinationResponse() },
        { "/tracker.js"_s,       { { { "Content-Type"_s, javaScriptContentType } }, "window.trackingScriptURL = document.URL;"_s } },
        { "/widget.js"_s,        { { { "Content-Type"_s, javaScriptContentType } }, "window.crossSiteScriptURL = document.URL;"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    // Filtering may remove any subset of the link's query parameters, so serve the destination page for every
    // order-preserving subset of them. The empty subset is the bare destination path registered above.
    NSArray<NSString *> *queryParameters = [[NSURLComponents componentsWithString:linkURLString].percentEncodedQuery componentsSeparatedByString:@"&"] ?: @[];
    RELEASE_ASSERT(queryParameters.count < 16);
    HashSet<String> registeredPaths { destinationPath };
    for (unsigned subset = 1; subset < (1u << queryParameters.count); ++subset) {
        StringBuilder path;
        path.append(destinationPath);
        bool isFirstParameter = true;
        for (NSUInteger i = 0; i < queryParameters.count; ++i) {
            if (!(subset & (1u << i)))
                continue;
            path.append(isFirstParameter ? '?' : '&', String { queryParameters[i] });
            isFirstParameter = false;
        }
        if (auto pathString = path.toString(); registeredPaths.add(pathString).isNewEntry)
            server.addResponse(WTF::move(pathString), destinationResponse());
    }

    RetainPtr<TestNavigationDelegate> navigationDelegate;
    RetainPtr webView = createWebViewForConsistentQueryParameterFiltering(server, navigationDelegate, filterNavigations, browsingMode);

    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:sourceURLString]).get()]).get()];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"document.querySelector('a').click()" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    return {
        webView.get().URL.absoluteString,
        [webView objectByEvaluatingJavaScript:@"window.firstPartyScriptURL"],
        [webView objectByEvaluatingJavaScript:@"window.crossSiteScriptURL"],
        [webView objectByEvaluatingJavaScript:@"window.trackingScriptURL"],
    };
}

TEST(AdvancedPrivacyProtections, ConsistentlyRemoveAllQueryParametersOnCrossSiteNavigationWithHighLevel)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };

    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering.internal/source.html", @"https://site.example/destination.html?foo=123&hello=456");

    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.webViewURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.firstPartyScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.crossSiteScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.trackingScriptURL.get());
}

TEST(AdvancedPrivacyProtections, ConsistentlyHideQueryParametersFromAllScriptsWithHighLevel)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };

    // Navigation filtering is disabled, so the parameters reach the page and only the bindings are adjusted.
    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering.internal/source.html", @"https://site.example/destination.html?hello=123", NO);

    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=123", result.webViewURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.firstPartyScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.crossSiteScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.trackingScriptURL.get());
}

TEST(AdvancedPrivacyProtections, ConsistentlyHideQueryParametersFromCrossSiteScriptsOnlyWithMediumLevelWithoutNavigationFiltering)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };

    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"https://site.example/destination.html?hello=123", NO);

    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=123", result.webViewURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=123", result.firstPartyScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.crossSiteScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.trackingScriptURL.get());
}

TEST(AdvancedPrivacyProtections, ConsistentlyRemoveAllQueryParametersWithPrivateOnlyLevelInPrivateBrowsing)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };

    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering-private.internal/source.html", @"https://site.example/destination.html?hello=456", YES, BrowsingMode::Private);

    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.webViewURL.get());
}

TEST(AdvancedPrivacyProtections, DoNotRemoveAllQueryParametersWithPrivateOnlyLevelInRegularBrowsing)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };

    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering-private.internal/source.html", @"https://site.example/destination.html?hello=456", YES, BrowsingMode::Regular);

    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=456", result.webViewURL.get());
}

TEST(AdvancedPrivacyProtections, ConsistentlyRemoveAllQueryParametersWithAllModesLevelInRegularBrowsing)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };

    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering.internal/source.html", @"https://site.example/destination.html?hello=456", YES, BrowsingMode::Regular);

    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.webViewURL.get());
}

TEST(AdvancedPrivacyProtections, ConsistentlyRemoveAllQueryParametersWithMixedLevelsInPrivateBrowsing)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };

    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering-mixed.internal/source.html", @"https://site.example/destination.html?hello=123", YES, BrowsingMode::Private);

    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.webViewURL.get());
}

TEST(AdvancedPrivacyProtections, ConsistentlyHideQueryParametersFromTrackingScriptsWithMixedLevelsInRegularBrowsing)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };

    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering-mixed.internal/source.html", @"https://site.example/destination.html?hello=123", YES, BrowsingMode::Regular);

    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=123", result.webViewURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=123", result.firstPartyScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=123", result.crossSiteScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.trackingScriptURL.get());
}

TEST(AdvancedPrivacyProtections, DoNotRemoveAllQueryParametersOnSameSiteNavigationWithHighLevel)
{
    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering.internal/source.html", @"https://www.consistentqueryparameterfiltering.internal/destination.html?hello=456");

    EXPECT_WK_STREQ(@"https://www.consistentqueryparameterfiltering.internal/destination.html?hello=456", result.webViewURL.get());
}

TEST(AdvancedPrivacyProtections, ConsistentlyRemoveTrackingQueryParametersWithLowEntropyValuesOnSameSiteNavigationWithHighLevel)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };

    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering.internal/source.html", @"https://www.consistentqueryparameterfiltering.internal/destination.html?foo=123&hello=456");

    EXPECT_WK_STREQ(@"https://www.consistentqueryparameterfiltering.internal/destination.html?hello=456", result.webViewURL.get());
}

TEST(AdvancedPrivacyProtections, DoNotRemoveAllQueryParametersFromCrossSiteSubframeWithHighLevel)
{
    QueryParameterRequestSwizzler swizzler { @[ @"foo" ], @[ @"" ], @[ @"" ] };

    constexpr auto frameHTML = "<script>parent.postMessage(location.href, '*');</script>"_s;
    HTTPServer server({
        { "/parent.html"_s, { "<script>window.frameURL = new Promise(resolve => addEventListener('message', event => resolve(event.data)));</script>"
            "<iframe src='https://site.example/frame.html?hello=456'></iframe>"_s } },
        { "/frame.html"_s,  { frameHTML } },
        { "/frame.html?hello=456"_s,  { frameHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr<TestNavigationDelegate> navigationDelegate;
    RetainPtr webView = createWebViewForConsistentQueryParameterFiltering(server, navigationDelegate);

    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:@"https://consistentqueryparameterfiltering.internal/parent.html"]).get()]).get()];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ(@"https://site.example/frame.html?hello=456", [webView objectByCallingAsyncFunction:@"return await window.frameURL" withArguments:nil]);
}

TEST(AdvancedPrivacyProtections, ConsistentlyHideQueryParametersFromTrackingScriptsWithLowLevel)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };

    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering-low.internal/source.html", @"https://site.example/destination.html?hello=123");

    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=123", result.webViewURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=123", result.firstPartyScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=123", result.crossSiteScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.trackingScriptURL.get());
}

TEST(AdvancedPrivacyProtections, ConsistentlyHideQueryParametersFromCrossSiteScriptsWithMediumLevelOnSource)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };

    auto result = navigateWithConsistentQueryParameterFiltering(@"https://consistentqueryparameterfiltering-medium.internal/source.html", @"https://site.example/destination.html?hello=123");

    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=123", result.webViewURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html?hello=123", result.firstPartyScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.crossSiteScriptURL.get());
    EXPECT_WK_STREQ(@"https://site.example/destination.html", result.trackingScriptURL.get());
}

TEST(AdvancedPrivacyProtections, ConsistentlyHideQueryParametersFromCrossSiteScriptsWithMediumLevelOnDestination)
{
    AllowedLinkFilteringDataRequestSwizzler allowListSwizzler { @[ @"preserveMe" ] };
    QueryParameterRequestSwizzler blockListSwizzler { @[ @"blockMe" ], @[ @"" ], @[ @"" ] };

    auto result = navigateWithConsistentQueryParameterFiltering(@"https://site.example/source.html", @"https://consistentqueryparameterfiltering-medium.internal/destination.html?hello=123");

    EXPECT_WK_STREQ(@"https://consistentqueryparameterfiltering-medium.internal/destination.html?hello=123", result.webViewURL.get());
    EXPECT_WK_STREQ(@"https://consistentqueryparameterfiltering-medium.internal/destination.html?hello=123", result.firstPartyScriptURL.get());
    EXPECT_WK_STREQ(@"https://consistentqueryparameterfiltering-medium.internal/destination.html", result.crossSiteScriptURL.get());
}

TEST(AdvancedPrivacyProtections, HideScreenMetricsFromBindings)
{
#if PLATFORM(IOS_FAMILY)
    IPadUserInterfaceSwizzler userInterfaceSwizzler;
#endif

    [TestProtocol registerWithScheme:@"https"];

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
#if PLATFORM(MAC)
    [uiDelegate setGetWindowFrameWithCompletionHandler:^(WKWebView *view, void(^completionHandler)(CGRect)) {
        auto viewBounds = view.bounds;
        return completionHandler(CGRectMake(100, 100, CGRectGetWidth(viewBounds), CGRectGetHeight(viewBounds)));
    }];
#endif

    auto webView = createWebViewWithAdvancedPrivacyProtections();

    [webView setUIDelegate:uiDelegate.get()];
    [webView synchronouslyLoadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:@"https://bundle-file/simple-responsive-page.html"]).get()]).get()];

    auto bruteForceMediaQueryScript = [](NSString *key) -> NSString * {
        return [NSString stringWithFormat:@"(function() {"
            "    const maximumValue = 10000;"
            "    for (let i = 0; i < maximumValue; ++i) {"
            "        if (matchMedia(`(%@ <= ${i}px)`).matches)"
            "            return i;"
            "    }"
            "    return maximumValue;"
            "})()", key];
    };

    auto innerWidth = [[webView objectByEvaluatingJavaScript:@"innerWidth"] intValue];
    auto innerHeight = [[webView objectByEvaluatingJavaScript:@"innerHeight"] intValue];

    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"screenX"] intValue]);
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"screenY"] intValue]);
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"screen.availLeft"] intValue]);
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"screen.availTop"] intValue]);
    EXPECT_EQ(innerWidth, [[webView objectByEvaluatingJavaScript:@"screen.availWidth"] intValue]);
    EXPECT_EQ(innerHeight, [[webView objectByEvaluatingJavaScript:@"screen.availHeight"] intValue]);
    EXPECT_EQ(innerWidth, [[webView objectByEvaluatingJavaScript:@"outerWidth"] intValue]);
    EXPECT_EQ(innerHeight, [[webView objectByEvaluatingJavaScript:@"outerHeight"] intValue]);
    EXPECT_EQ(innerWidth, [[webView objectByEvaluatingJavaScript:bruteForceMediaQueryScript(@"device-width")] intValue]);
    EXPECT_EQ(innerHeight, [[webView objectByEvaluatingJavaScript:bruteForceMediaQueryScript(@"device-height")] intValue]);
}

TEST(AdvancedPrivacyProtections, HideScreenSizeWithScaledPage)
{
#if PLATFORM(IOS_FAMILY)
    IPadUserInterfaceSwizzler userInterfaceSwizzler;
#endif

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    [webView synchronouslyLoadTestPageNamed:@"simple"];

    auto screenSizeBeforeScaling = [webView computeScreenSizeForBindings];
    EXPECT_EQ(800, screenSizeBeforeScaling.width);
    EXPECT_EQ(600, screenSizeBeforeScaling.height);

    [webView _setPageScale:2 withOrigin:CGPointZero];
    [webView waitForNextPresentationUpdate];

    auto screenSizeAfterScaling = [webView computeScreenSizeForBindings];
    EXPECT_EQ(800, screenSizeAfterScaling.width);
    EXPECT_EQ(600, screenSizeAfterScaling.height);
}

#if PLATFORM(IOS_FAMILY)

static std::unique_ptr<InstanceMethodSwizzler> makeScreenSizeSwizzler(CGSize size)
{
    return makeUnique<InstanceMethodSwizzler>(
        UIScreen.class,
        @selector(_referenceBounds),
        imp_implementationWithBlock([size](UIScreen *) {
            return CGRectMake(0, 0, size.width, size.height);
        })
    );
}

TEST(AdvancedPrivacyProtections, ClampScreenSizeToFixedValues)
{
    IPhoneUserInterfaceSwizzler userInterfaceSwizzler;
    auto runTestWithScreenSize = [](CGSize actualScreenSize, CGSize expectedSize) {
        auto screenSizeSwizzler = makeScreenSizeSwizzler(actualScreenSize);
        auto webView = createWebViewWithAdvancedPrivacyProtections();
        [webView synchronouslyLoadTestPageNamed:@"simple"];

        auto sizeForBindings = [webView computeScreenSizeForBindings];
        EXPECT_EQ(expectedSize.width, sizeForBindings.width);
        EXPECT_EQ(expectedSize.height, sizeForBindings.height);
    };

    runTestWithScreenSize(CGSizeMake(320, 568), CGSizeMake(320, 568));
    runTestWithScreenSize(CGSizeMake(388, 844), CGSizeMake(390, 844));
    runTestWithScreenSize(CGSizeMake(390, 848), CGSizeMake(390, 844));
    runTestWithScreenSize(CGSizeMake(440, 900), CGSizeMake(414, 896));
}

#endif // PLATFORM(IOS_FAMILY)

TEST(AdvancedPrivacyProtections, AddNoiseToWebAudioAPIs)
{
    auto testURL = [NSBundle.test_resourcesBundle URLForResource:@"audio-fingerprinting" withExtension:@"html"];
    auto resourcesURL = NSBundle.test_resourcesBundle.resourceURL;

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    auto webViewWithFiltering = createWebViewLinkDecorationFiltering(YES);
    [webView loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webView _test_waitForDidFinishNavigation];

    [webViewWithFiltering loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"test://consistentQueryParameterFiltering-tracker.internal/audio-fingerprinting.html"]]];
    [webViewWithFiltering _test_waitForDidFinishNavigation];

    auto checkFingerprintForNoise = [&](NSString *functionName) {
        auto scriptToRun = [NSString stringWithFormat:@"return %@()", functionName];
        auto values = std::pair {
            [[webView callAsyncJavaScriptAndWait:scriptToRun] floatValue],
            [[webView callAsyncJavaScriptAndWait:scriptToRun] floatValue]
        };
        EXPECT_NE(values.first, values.second);

        auto valuesWithFiltering = std::pair {
            [[webViewWithFiltering callAsyncJavaScriptAndWait:scriptToRun] floatValue],
            [[webViewWithFiltering callAsyncJavaScriptAndWait:scriptToRun] floatValue]
        };
        EXPECT_NE(valuesWithFiltering.first, valuesWithFiltering.second);
    };

    checkFingerprintForNoise(@"testOscillatorCompressor");
    checkFingerprintForNoise(@"testOscillatorCompressorAfterCopyToChannel");
    checkFingerprintForNoise(@"testOscillatorCompressorAfterCopyToChannelAtOffset");
    checkFingerprintForNoise(@"testOscillatorCompressorWorklet");
    checkFingerprintForNoise(@"testOscillatorCompressorAnalyzer");
    checkFingerprintForNoise(@"testLoopingOscillatorCompressorBiquadFilter");
}

TEST(AdvancedPrivacyProtections, WebAudioNoiseInjectionWithFeedbackCycle)
{
    // With advanced privacy protections enabled, OfflineAudioContext sets up noise injection
    // by walking the node graph. That walk must terminate even when the graph contains a
    // feedback cycle; otherwise rendering hangs while holding the graph lock. Confirm the
    // render completes by checking it returns the expected rendered length.
    auto testURL = [NSBundle.test_resourcesBundle URLForResource:@"audio-fingerprinting" withExtension:@"html"];
    auto resourcesURL = NSBundle.test_resourcesBundle.resourceURL;

    auto webView = createWebViewWithAdvancedPrivacyProtections();
    [webView loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_EQ(5000, [[webView callAsyncJavaScriptAndWait:@"return testFeedbackCycle()"] intValue]);
}

TEST(AdvancedPrivacyProtections, AddNoiseToWebAudioAPIsAfterMultiplePSON)
{
    [TestProtocol registerWithScheme:@"https"];

    HTTPServer server({
        { "/landing"_s, { "<script>window.result = document.referrer;</script>"_s } },
    }, HTTPServer::Protocol::Http);

    server.addResponse("/"_s, { { { "Cross-Origin-Opener-Policy"_s, "same-origin"_s }, { "Refresh"_s, "1;URL=https://bundle-file/audio-fingerprinting.html"_s } }, "body"_s });

    auto webView = createWebViewWithAdvancedPrivacyProtections(NO);
    __block bool didCallDecisionHandler { false };
    __block bool finishedSuccessfully { false };

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if ([action.request.URL.host isEqualToString:@"bundle-file"])
            didCallDecisionHandler = true;
        preferences._networkConnectionIntegrityPolicy = _WKWebsiteNetworkConnectionIntegrityPolicyEnhancedTelemetry | _WKWebsiteNetworkConnectionIntegrityPolicyEnabled | _WKWebsiteNetworkConnectionIntegrityPolicyRequestValidation | _WKWebsiteNetworkConnectionIntegrityPolicySanitizeLookalikeCharacters;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedSuccessfully = true;
    };
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:makeString("http://localhost:"_s, server.port(), "/"_s).createNSString().get()]).get()]).get()];
    Util::run(&didCallDecisionHandler);
    finishedSuccessfully = false;
    Util::run(&finishedSuccessfully);

    auto checkFingerprintForNoise = [&](NSString *functionName) {
        auto scriptToRun = [NSString stringWithFormat:@"return %@()", functionName];
        auto values = std::pair {
            [[webView callAsyncJavaScriptAndWait:scriptToRun] floatValue],
            [[webView callAsyncJavaScriptAndWait:scriptToRun] floatValue]
        };
        EXPECT_NE(values.first, values.second);
    };

    checkFingerprintForNoise(@"testOscillatorCompressor");
    checkFingerprintForNoise(@"testOscillatorCompressorWorklet");
    checkFingerprintForNoise(@"testOscillatorCompressorAnalyzer");
    checkFingerprintForNoise(@"testLoopingOscillatorCompressorBiquadFilter");
}

TEST(AdvancedPrivacyProtections, AddNoiseToWebAudioAPIsAfterReducingPrivacyProtectionsAndMultiplePSON)
{
    [TestProtocol registerWithScheme:@"https"];

    HTTPServer server({
        { "/index2.html"_s, { { { "Cross-Origin-Opener-Policy"_s, "same-origin"_s }, { "Refresh"_s, "1;URL=https://bundle-file/audio-fingerprinting.html"_s } }, "body"_s } },
    }, HTTPServer::Protocol::Http);

    server.addResponse("/index1.html"_s, { makeString("<a href='http://127.0.0.1:"_s, server.port(), "/index2.html'>Link</a>"_s) });

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate setDecidePolicyForNavigationActionWithPreferences:[&](WKNavigationAction *action, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        [preferences _setNetworkConnectionIntegrityPolicy:_WKWebsiteNetworkConnectionIntegrityPolicyEnabled | _WKWebsiteNetworkConnectionIntegrityPolicySanitizeLookalikeCharacters | _WKWebsiteNetworkConnectionIntegrityPolicyEnhancedTelemetry];
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    }];

    auto webView = webViewAfterCrossSiteNavigationWithReducedPrivacy(makeString("http://localhost:"_s, server.port(), "/index1.html"_s).createNSString().get());

    [webView setNavigationDelegate:navigationDelegate.get()];
    [navigationDelegate waitForDidFinishNavigation];

    auto checkFingerprintForNoise = [&](NSString *functionName) {
        auto scriptToRun = [NSString stringWithFormat:@"return %@()", functionName];
        auto values = std::pair {
            [[webView callAsyncJavaScriptAndWait:scriptToRun] floatValue],
            [[webView callAsyncJavaScriptAndWait:scriptToRun] floatValue]
        };
        EXPECT_NE(values.first, values.second);
    };

    checkFingerprintForNoise(@"testOscillatorCompressor");
}

TEST(AdvancedPrivacyProtections, VerifyHashFromNoisyCanvas2DAPI)
{
    auto testURL = [NSBundle.test_resourcesBundle URLForResource:@"canvas-fingerprinting" withExtension:@"html"];
    auto resourcesURL = NSBundle.test_resourcesBundle.resourceURL;

    auto webView1 = createWebViewWithAdvancedPrivacyProtections(NO);
    auto webView2 = createWebViewWithAdvancedPrivacyProtections(NO);
    auto webViewWithPrivacyProtections1 = createWebViewWithAdvancedPrivacyProtections();
    auto webViewWithPrivacyProtections2 = createWebViewWithAdvancedPrivacyProtections();

    [webView1 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webView1 _test_waitForDidFinishNavigation];
    [webView2 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webView2 _test_waitForDidFinishNavigation];
    [webViewWithPrivacyProtections1 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webViewWithPrivacyProtections1 _test_waitForDidFinishNavigation];
    [webViewWithPrivacyProtections2 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webViewWithPrivacyProtections2 _test_waitForDidFinishNavigation];

    auto scriptToRun = @"return fullCanvasHash()";
    auto values = std::pair {
        [webView1 callAsyncJavaScriptAndWait:scriptToRun],
        [webView2 callAsyncJavaScriptAndWait:scriptToRun]
    };
#if !CPU(X86_64)
    // FIXME: Enable this check on x86_64 when rdar://115137641 is resolved.
    EXPECT_TRUE([values.first isEqualToString:values.second]);
#endif

    values = std::pair {
        [webView1 callAsyncJavaScriptAndWait:scriptToRun],
        [webViewWithPrivacyProtections1 callAsyncJavaScriptAndWait:scriptToRun]
    };
    EXPECT_FALSE([values.first isEqualToString:values.second]);

    values = std::pair {
        [webViewWithPrivacyProtections1 callAsyncJavaScriptAndWait:scriptToRun],
        [webViewWithPrivacyProtections2 callAsyncJavaScriptAndWait:scriptToRun],
    };
    EXPECT_FALSE([values.first isEqualToString:values.second]);
}

// FIXME when webkit.org/b/311210 is resolved.
#if PLATFORM(IOS) && defined(NDEBUG)
TEST(AdvancedPrivacyProtections, DISABLED_VerifyPixelsFromNoisyCanvas2DAPI)
#else
TEST(AdvancedPrivacyProtections, VerifyPixelsFromNoisyCanvas2DAPI)
#endif
{
    constexpr auto zeroPrefix = 380;
    constexpr auto channelsPerPixel = 4;

    auto testURL = [NSBundle.test_resourcesBundle URLForResource:@"canvas-fingerprinting" withExtension:@"html"];
    auto resourcesURL = NSBundle.test_resourcesBundle.resourceURL;

    auto webView1 = createWebViewWithAdvancedPrivacyProtections(NO);
    auto webView2 = createWebViewWithAdvancedPrivacyProtections(NO);
    auto webViewWithPrivacyProtections1 = createWebViewWithAdvancedPrivacyProtections();
    auto webViewWithPrivacyProtections2 = createWebViewWithAdvancedPrivacyProtections();

    [webView1 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webView1 _test_waitForDidFinishNavigation];

    [webView2 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webView2 _test_waitForDidFinishNavigation];

    [webViewWithPrivacyProtections1 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webViewWithPrivacyProtections1 _test_waitForDidFinishNavigation];

    [webViewWithPrivacyProtections2 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webViewWithPrivacyProtections2 _test_waitForDidFinishNavigation];

    auto checkCanvasPixels = [&](NSString *functionName, size_t length, Function<void(NSArray *, NSArray *, int, int)> expect) {
        // This is a larger tolerance than we'd like, but the lossy nature of the premultiplied conversion doesn't give us many options.
        constexpr auto maxPixelDifferenceTolerance = 8;
        auto scriptToRun = [NSString stringWithFormat:@"return %@(%zu)", functionName, length];

        NSArray *arr1 = [webView1 callAsyncJavaScriptAndWait:scriptToRun];
        NSArray *arr2 = [webView2 callAsyncJavaScriptAndWait:scriptToRun];

        EXPECT_TRUE([arr1 isEqualToArray:arr2]);
        EXPECT_NE(arr1.count, 0u);
        EXPECT_NE(arr2.count, 0u);
        EXPECT_EQ(arr1.count, arr2.count);

        NSArray *arrWithPrivacyProtections1 = [webViewWithPrivacyProtections1 callAsyncJavaScriptAndWait:scriptToRun];

        expect(arr1, arrWithPrivacyProtections1, maxPixelDifferenceTolerance, __LINE__);
        EXPECT_NE(arrWithPrivacyProtections1.count, 0u);

        NSArray *arrWithPrivacyProtections2 = [webViewWithPrivacyProtections2 callAsyncJavaScriptAndWait:scriptToRun];

        expect(arr1, arrWithPrivacyProtections2, maxPixelDifferenceTolerance, __LINE__);
        EXPECT_NE(arrWithPrivacyProtections2.count, 0u);

        expect(arrWithPrivacyProtections1, arrWithPrivacyProtections2, maxPixelDifferenceTolerance * 2, __LINE__);
    };

    auto checkCanvasPixelsEqual = [&](NSString *functionName, int length, int primaryLine) {
        checkCanvasPixels(functionName, length, [primaryLine](NSArray *arr1, NSArray *arr2, int, int secondaryLine) {
            EXPECT_TRUE([arr1 isEqualToArray:arr2]) << "Test at line " << primaryLine << " failed at line " << secondaryLine << "\narr1: " << arr1.description << "\narr2: " << arr2.description;
        });
    };

    auto checkCanvasPixelsNotEqual = [&](NSString *functionName, int length, int primaryLine) {
        checkCanvasPixels(functionName, length, [primaryLine](NSArray *arr1, NSArray *arr2, int tolerance, int secondaryLine) {
            EXPECT_FALSE([arr1 isEqualToArray:arr2]) << "Test at line " << primaryLine << " failed at line " << secondaryLine << "\narr1: " << arr1.description << "\narr2: " << arr2.description;
            for (auto i = 0u; i < arr1.count; i += 4) {
                int alpha1 = [arr1[i + 3] intValue];
                int alpha2 = [arr2[i + 3] intValue];
                EXPECT_LE(std::abs(alpha1 - alpha2), (tolerance / 2)) << "Test at line " << primaryLine << " failed at line " << secondaryLine << "\nAlpha at index (+3): " << i << " is not within tolerance: " << (tolerance / 2) << ". arr1 value: " << alpha1 << ", arr2 value: " << alpha2;

                auto red1 = [arr1[i] intValue];
                auto red2 = [arr2[i] intValue];
                EXPECT_LE(std::abs(std::round(static_cast<float>(red1 * alpha1) / 255) - std::round(static_cast<float>(red2 * alpha2) / 255)), tolerance) << "Test at line " << primaryLine << " failed at line " << secondaryLine << "\nindex: " << i << " is not within tolerance: " << tolerance << ". arr1 value: " << red1 << " (alpha: " << alpha1 << "), arr2 value: " << red2 << " (alpha: " << alpha2 << ")";

                auto green1 = [arr1[i + 1] intValue];
                auto green2 = [arr2[i + 1] intValue];
                EXPECT_LE(std::abs(std::round(static_cast<float>(green1 * alpha1) / 255) - std::round(static_cast<float>(green2 * alpha2) / 255)), tolerance) << "Test at line " << primaryLine << " failed at line " << secondaryLine << "\nindex (+1): " << i << " is not within tolerance: " << tolerance << ". arr1 value: " << green1 << " (alpha: " << alpha1 << "), arr2 value: " << green2 << " (alpha: " << alpha2 << ")";

                auto blue1 = [arr1[i + 2] intValue];
                auto blue2 = [arr2[i + 2] intValue];
                EXPECT_LE(std::abs(std::round(static_cast<float>(blue1 * alpha1) / 255) - std::round(static_cast<float>(blue2 * alpha2) / 255)), tolerance) << "Test at line " << primaryLine << " failed at line " << secondaryLine << "\nindex (+2): " << i << " is not within tolerance: " << tolerance << ". arr1 value: " << blue1 << " (alpha: " << alpha1 << "), arr2 value: " << blue2 << " (alpha: " << alpha2 << ")";
            }
        });
    };

    checkCanvasPixelsEqual(@"initialTextCanvasImageDataAsArray", zeroPrefix * channelsPerPixel, __LINE__);
    checkCanvasPixelsNotEqual(@"initialTextCanvasImageDataAsArray", 300 * 200 * channelsPerPixel, __LINE__);

    checkCanvasPixelsEqual(@"initialHorizontalLinearGradientCanvasImageDataAsArray", 1 * channelsPerPixel, __LINE__);
    checkCanvasPixelsNotEqual(@"initialHorizontalLinearGradientCanvasImageDataAsArray", 30 * 2 * channelsPerPixel, __LINE__);

    auto scriptToRun = @"return isHorizontalLinearGradientCanvasGradient()";
    EXPECT_TRUE([webView1 callAsyncJavaScriptAndWait:scriptToRun]);
    EXPECT_TRUE([webView2 callAsyncJavaScriptAndWait:scriptToRun]);
    EXPECT_TRUE([webViewWithPrivacyProtections1 callAsyncJavaScriptAndWait:scriptToRun]);
    EXPECT_TRUE([webViewWithPrivacyProtections2 callAsyncJavaScriptAndWait:scriptToRun]);

    checkCanvasPixelsEqual(@"initialVerticalLinearGradientCanvasImageDataAsArray", 2, __LINE__);
    checkCanvasPixelsNotEqual(@"initialVerticalLinearGradientCanvasImageDataAsArray", 2 * 30 * channelsPerPixel, __LINE__);

    scriptToRun = @"return isVerticalLinearGradientCanvasGradient()";
    EXPECT_TRUE([webView1 callAsyncJavaScriptAndWait:scriptToRun]);
    EXPECT_TRUE([webView2 callAsyncJavaScriptAndWait:scriptToRun]);
    EXPECT_TRUE([webViewWithPrivacyProtections1 callAsyncJavaScriptAndWait:scriptToRun]);
    EXPECT_TRUE([webViewWithPrivacyProtections2 callAsyncJavaScriptAndWait:scriptToRun]);

    checkCanvasPixelsEqual(@"initialRadialGradientCanvasImageDataAsArray", 1 * channelsPerPixel, __LINE__);
    checkCanvasPixelsNotEqual(@"initialRadialGradientCanvasImageDataAsArray", 300 * channelsPerPixel, __LINE__);
}

TEST(AdvancedPrivacyProtections, VerifyDataURLFromNoisyWebGLAPI)
{
    auto testURL = [NSBundle.test_resourcesBundle URLForResource:@"canvas-fingerprinting" withExtension:@"html"];
    auto resourcesURL = NSBundle.test_resourcesBundle.resourceURL;

    auto webView1 = createWebViewWithAdvancedPrivacyProtections(NO);
    auto webView2 = createWebViewWithAdvancedPrivacyProtections(NO);
    auto webViewWithPrivacyProtections1 = createWebViewWithAdvancedPrivacyProtections();
    auto webViewWithPrivacyProtections2 = createWebViewWithAdvancedPrivacyProtections();

    [webView1 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webView1 _test_waitForDidFinishNavigation];
    [webView2 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webView2 _test_waitForDidFinishNavigation];
    [webViewWithPrivacyProtections1 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webViewWithPrivacyProtections1 _test_waitForDidFinishNavigation];
    [webViewWithPrivacyProtections2 loadFileRequest:[NSURLRequest requestWithURL:testURL] allowingReadAccessToURL:resourcesURL];
    [webViewWithPrivacyProtections2 _test_waitForDidFinishNavigation];

    auto scriptToRun = @"return webGLGradientCanvasDataURL()";
    auto values = std::pair {
        [webView1 callAsyncJavaScriptAndWait:scriptToRun],
        [webView2 callAsyncJavaScriptAndWait:scriptToRun]
    };
    EXPECT_TRUE([values.first isEqualToString:values.second]);

    values = std::pair {
        [webView1 callAsyncJavaScriptAndWait:scriptToRun],
        [webViewWithPrivacyProtections1 callAsyncJavaScriptAndWait:scriptToRun]
    };
    EXPECT_FALSE([values.first isEqualToString:values.second]);

    values = std::pair {
        [webViewWithPrivacyProtections1 callAsyncJavaScriptAndWait:scriptToRun],
        [webViewWithPrivacyProtections2 callAsyncJavaScriptAndWait:scriptToRun],
    };
    EXPECT_FALSE([values.first isEqualToString:values.second]);
}

TEST(AdvancedPrivacyProtections, Canvas2DQuirks)
{
    auto *script = @"let canvas = document.createElement(\"canvas\"); canvas.width = 280; canvas.height = 60; let ctx = canvas.getContext(\"2d\"); ctx.fillText(\"<@nv45. F1n63r,Pr1n71n6!\", 10, 40); canvas.toDataURL();";
    auto *paddedScript = [script stringByPaddingToLength:212053 withString:@" " startingAtIndex:0];
    EXPECT_NOT_NULL(paddedScript);
    EXPECT_EQ(paddedScript.length, 212053u);

    const auto dataURL = @"data:image/png;base64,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A";

    HTTPServer httpsServer({
        { "/"_s, { { }, "index"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPSProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPSProxyPort: @(httpsServer.port())
    }];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    auto webView = createWebViewWithAdvancedPrivacyProtections(YES, { }, dataStore.get());

    __block bool finishedSuccessfully { false };
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().didReceiveAuthenticationChallenge = ^(WKWebView *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
        completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
    };
    delegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        completionHandler(WKNavigationActionPolicyAllow);
    };
    delegate.get().didFailProvisionalNavigation = ^(WKWebView *, WKNavigation *, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_EQ(0, error.code);
    };
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedSuccessfully = true;
    };
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:@"https://site.example/"]).get()]).get()];

    while (!finishedSuccessfully)
        TestWebKitAPI::Util::spinRunLoop(5);

    [webView waitForNextPresentationUpdate];

    __block bool doneEvaluatingJavaScript { false };
    const auto completionHandler = ^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_WK_STREQ(@"", [error.userInfo objectForKey:_WKJavaScriptExceptionMessageErrorKey]);
        EXPECT_WK_STREQ(@"", error.domain);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_WK_STREQ(dataURL, (NSString *)value);
        doneEvaluatingJavaScript = true;
    };

    [webView evaluateJavaScript:paddedScript completionHandler:completionHandler];
    TestWebKitAPI::Util::run(&doneEvaluatingJavaScript);
    EXPECT_TRUE(finishedSuccessfully);

    finishedSuccessfully = false;
    [webView loadRequest:adoptNS([[NSURLRequest alloc] initWithURL:adoptNS([[NSURL alloc] initWithString:@"https://site.example/"]).get()]).get()];

    while (!finishedSuccessfully)
        TestWebKitAPI::Util::spinRunLoop(5);

    [webView waitForNextPresentationUpdate];

    doneEvaluatingJavaScript = false;
    [webView evaluateJavaScript:script completionHandler:^(id value, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_TRUE([value isKindOfClass:[NSString class]]);
        EXPECT_FALSE([dataURL isEqualToString:(NSString *)value]);
        EXPECT_GT(((NSString *)value).length, 0u);
        doneEvaluatingJavaScript = true;
    }];
    TestWebKitAPI::Util::run(&doneEvaluatingJavaScript);
    EXPECT_TRUE(finishedSuccessfully);
}

inline static String sharedWorkerMainBytes()
{
    return R"TESTRESOURCE(
        <!DOCTYPE html>
        <html>
        <head>
        <script>
        const worker = new SharedWorker("SharedWorker.js");
        worker.port.onmessage = function(event) {
            document.querySelector("code").textContent = event.data;
        };
        worker.port.postMessage({ command: "draw" });
        </script>
        </head>
        <body>
            <h1>SharedWorker</h1>
            The result is: <code></code>
        </body>
        </html>
        )TESTRESOURCE"_s;
}

inline static String sharedWorkerBytes()
{
    return String::fromUTF8(R"TESTRESOURCE(
        onconnect = (event) => {
            const port = event.ports[0];
            port.onmessage = function(event) {
                if (event.data.command !== "draw")
                    return;

                const offscreen = new OffscreenCanvas(200, 200);
                const context = offscreen.getContext("2d");

                const gradient = context.createLinearGradient(0, 0, 200, 0);
                gradient.addColorStop(0, "red");
                gradient.addColorStop(1, "blue");

                context.fillStyle = gradient;
                context.fillRect(0, 0, 200, 200);

                context.fillStyle = "white";
                context.font = "48px serif";
                context.fillText("🙃", 10, 50);

                offscreen.convertToBlob().then(blob => {
                    const reader = new FileReader;
                    reader.onloadend = async () => {
                        const base64 = reader.result.split(",")[1];
                        const bytes = new Uint8Array(atob(base64).split("").map(char => char.charCodeAt(0)));
                        const hashBuffer = await crypto.subtle.digest("SHA-256", bytes);
                        const hashArray = Array.from(new Uint8Array(hashBuffer));
                        const hexRepresentation = hashArray.map(byte => byte.toString(16).padStart(2, "0")).join("");
                        port.postMessage(hexRepresentation);
                    };
                    reader.readAsDataURL(blob);
                });
            };
        };
        )TESTRESOURCE");
}

TEST(AdvancedPrivacyProtections, NoiseInjectionForOffscreenCanvasInSharedWorker)
{
    auto server = HTTPServer { {
        { "/"_s, { sharedWorkerMainBytes() } },
        { "/SharedWorker.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, sharedWorkerBytes() } }
    } };

    auto computeHash = [&](TestWKWebView *webView) {
        [webView synchronouslyLoadRequest:server.request("/"_s)];

        RetainPtr<NSString> result;
        Util::waitForConditionWithLogging([&] {
            result = [webView stringByEvaluatingJavaScript:@"document.querySelector('code').textContent"];
            return [result length] > 0;
        }, 3, @"Failed to compute hash using OffscreenCanvas.");
        return result.autorelease();
    };

    RetainPtr hashWithoutNoiseInjectionInEphemeralStore = computeHash(createWebViewWithAdvancedPrivacyProtections(NO, nil, WKWebsiteDataStore.nonPersistentDataStore).get());
    RetainPtr hashWithoutNoiseInjectionInDefaultStore = computeHash(createWebViewWithAdvancedPrivacyProtections(NO, nil, WKWebsiteDataStore.defaultDataStore).get());
    RetainPtr hashWithNoiseInjectionInEphemeralStore = computeHash(createWebViewWithAdvancedPrivacyProtections(YES, nil, WKWebsiteDataStore.nonPersistentDataStore).get());
    EXPECT_NOT_NULL(hashWithoutNoiseInjectionInEphemeralStore);
    EXPECT_NOT_NULL(hashWithoutNoiseInjectionInDefaultStore);
    EXPECT_NOT_NULL(hashWithNoiseInjectionInEphemeralStore);
    EXPECT_FALSE([hashWithNoiseInjectionInEphemeralStore isEqual:hashWithoutNoiseInjectionInDefaultStore.get()]);
    EXPECT_FALSE([hashWithNoiseInjectionInEphemeralStore isEqual:hashWithoutNoiseInjectionInEphemeralStore.get()]);
}

} // namespace TestWebKitAPI

#endif // ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
