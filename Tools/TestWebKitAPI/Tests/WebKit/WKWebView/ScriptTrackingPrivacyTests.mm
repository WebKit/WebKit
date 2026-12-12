/*
 * Copyright (C) 2024-2025 Apple Inc. All rights reserved.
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

#if ENABLE(SCRIPT_TRACKING_PRIVACY_PROTECTIONS)

#import "Helpers/cocoa/HTTPServer.h"
#import "InstanceMethodSwizzler.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "TestURLSchemeHandler.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/ios/UserInterfaceSwizzler.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <WebKit/WKContentRuleListStore.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <pal/cocoa/SPIConstants.h>
#import <wtf/BlockPtr.h>
#import <wtf/RunLoop.h>
#import <wtf/Seconds.h>
#import <wtf/Vector.h>
#import <wtf/text/MakeString.h>

#import <pal/cocoa/WebPrivacySoftLink.h>

@interface WKWebsiteDataStore (ScriptTrackingPrivacyTests)
- (void)deleteAllCookiesAndLocalStorage;
@property (nonatomic, readonly) NSArray<NSHTTPCookie *> *allCookies;
@end

@implementation WKWebsiteDataStore (ScriptTrackingPrivacyTests)

- (void)deleteAllCookiesAndLocalStorage
{
    __block bool done = false;
    [self removeDataOfTypes:[NSSet setWithObjects:WKWebsiteDataTypeCookies, WKWebsiteDataTypeLocalStorage, nil] modifiedSince:NSDate.distantPast completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

- (NSArray<NSHTTPCookie *> *)allCookies
{
    __block RetainPtr<NSArray<NSHTTPCookie *>> result;
    __block bool done = false;
    [self.httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies) {
        result = cookies;
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    return result.autorelease();
}

@end

@interface TestWPFingerprintingScript : NSObject
- (instancetype)initWithHost:(NSString *)host isFirstParty:(BOOL)firstParty isTopDomain:(BOOL)topDomain allowedCategories:(WPScriptAccessCategories)allowedCategories;
@property (nonatomic, readonly) NSString *host;
@property (nonatomic, readonly, getter=isFirstParty) BOOL firstParty;
@property (nonatomic, readonly, getter=isTopDomain) BOOL topDomain;
@property (nonatomic, readonly) WPScriptAccessCategories allowedCategories;
@end

@implementation TestWPFingerprintingScript {
    RetainPtr<NSString> _host;
}

- (instancetype)initWithHost:(NSString *)host isFirstParty:(BOOL)firstParty isTopDomain:(BOOL)topDomain allowedCategories:(WPScriptAccessCategories)allowedCategories
{
    if (!(self = [super init]))
        return nil;

    _host = adoptNS([host copy]);
    _firstParty = firstParty;
    _topDomain = topDomain;
    _allowedCategories = allowedCategories;
    return self;
}

- (NSString *)host
{
    return _host.get();
}

@end

namespace TestWebKitAPI {

static IMP makeFingerprintingScriptsRequestHandler(NSArray<NSString *> *hostNames, Vector<WPScriptAccessCategories>&& allowedCategories)
{
    return imp_implementationWithBlock([hostNames = RetainPtr { hostNames }, allowedCategories = WTF::move(allowedCategories)](WPResources *, WPResourceRequestOptions *, void(^completion)(NSArray<WPFingerprintingScript *> *, NSError *)) mutable {
        RunLoop::mainSingleton().dispatch([hostNames = WTF::move(hostNames), allowedCategories = WTF::move(allowedCategories), completion = makeBlockPtr(completion)] mutable {
            RetainPtr scripts = [NSMutableArray arrayWithCapacity:[hostNames count]];
            size_t index = 0;
            for (NSString *host in hostNames.get()) {
                RetainPtr script = adoptNS([[TestWPFingerprintingScript alloc]
                    initWithHost:host
                    isFirstParty:NO
                    isTopDomain:NO
                    allowedCategories:allowedCategories.isEmpty() ? WPScriptAccessCategoryNone : allowedCategories[index]]);
                [scripts addObject:(WPFingerprintingScript *)script.get()];
                index++;
            }
            completion(scripts.get(), nil);
        });
    });
}

class FingerprintingScriptsRequestSwizzler {
    WTF_MAKE_NONCOPYABLE(FingerprintingScriptsRequestSwizzler);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(FingerprintingScriptsRequestSwizzler);
public:
    FingerprintingScriptsRequestSwizzler(NSArray<NSString *> *hosts, Vector<WPScriptAccessCategories>&& allowedCategories = { })
    {
        m_swizzler = makeUnique<InstanceMethodSwizzler>(
            PAL::getWPResourcesClassSingleton(),
            @selector(requestFingerprintingScripts:completionHandler:),
            makeFingerprintingScriptsRequestHandler(hosts, WTF::move(allowedCategories))
        );
    }

private:
    std::unique_ptr<InstanceMethodSwizzler> m_swizzler;
};

static bool supportsFingerprintingScriptRequests()
{
    return PAL::isWebPrivacyFrameworkAvailable()
        && [PAL::getWPResourcesClassSingleton() instancesRespondToSelector:@selector(requestFingerprintingScripts:completionHandler:)];
}

static IMP makeTrackingPreventionContentRuleListHandler(NSArray<NSString *> *blockedHosts, bool& didInstallList)
{
    return imp_implementationWithBlock([blockedHosts = RetainPtr { blockedHosts }, didInstallList = &didInstallList](WPResources *, WKContentRuleListStore *store, void(^completion)(WKContentRuleList *, NSError *)) mutable {
        RetainPtr rules = [NSMutableArray arrayWithCapacity:[blockedHosts count]];
        for (NSString *host in blockedHosts.get()) {
            RetainPtr urlFilter = [host stringByReplacingOccurrencesOfString:@"." withString:@"\\."];
            [rules addObject:@{
                @"trigger": @{
                    @"url-filter": urlFilter.get(),
                    @"load-type": @[ @"third-party" ]
                },
                @"action": @{ @"type": @"block" }
            }];
        }

        RetainPtr sourceData = [NSJSONSerialization dataWithJSONObject:rules.get() options:0 error:nil];
        RetainPtr source = adoptNS([[NSString alloc] initWithData:sourceData.get() encoding:NSUTF8StringEncoding]);
        [store compileContentRuleListForIdentifier:@"TestWebKitAPI.TrackingPreventionContentRuleList" encodedContentRuleList:source.get() completionHandler:makeBlockPtr([completion = makeBlockPtr(completion), didInstallList](WKContentRuleList *list, NSError *error) {
            completion(list, error);
            *didInstallList = true;
        }).get()];
    });
}

static NSString * const unusedBlockedHost = @"unused-by-any-test.invalid";

static void installTrackingPreventionContentRuleList(WKWebsiteDataStore *dataStore, NSArray<NSString *> *blockedHosts)
{
    bool didInstallList = false;
    InstanceMethodSwizzler swizzler {
        PAL::getWPResourcesClassSingleton(),
        @selector(loadDefaultContentRuleListForStore:completionHandler:),
        makeTrackingPreventionContentRuleListHandler(blockedHosts, didInstallList)
    };

    [[NSNotificationCenter defaultCenter] postNotificationName:PAL::WPResourceDataChangedNotificationName object:nil userInfo:@{ PAL::WPNotificationUserInfoResourceTypeKey : @(WPResourceTypeDefaultTrackerBlockRules) }];
    Util::run(&didInstallList);

    __block bool fetchedDataRecords = false;
    [dataStore fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeCookies] completionHandler:^(NSArray<WKWebsiteDataRecord *> *) {
        fetchedDataRecords = true;
    }];
    Util::run(&fetchedDataRecords);
}

static RetainPtr<NSArray<NSString *>> trackingPreventionContentRuleListBlockedHosts;
static bool trackingPreventionContentRuleListNeedsReset = false;

class TrackingPreventionContentRuleListSwizzler {
    WTF_MAKE_NONCOPYABLE(TrackingPreventionContentRuleListSwizzler);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(TrackingPreventionContentRuleListSwizzler);
public:
    TrackingPreventionContentRuleListSwizzler(NSArray<NSString *> *blockedHosts)
    {
        trackingPreventionContentRuleListBlockedHosts = blockedHosts;
    }

    ~TrackingPreventionContentRuleListSwizzler()
    {
        trackingPreventionContentRuleListBlockedHosts = nil;
    }
};

static bool supportsTrackingPreventionContentRuleListRequests()
{
    return PAL::isWebPrivacyFrameworkAvailable()
        && [PAL::getWPResourcesClassSingleton() instancesRespondToSelector:@selector(loadDefaultContentRuleListForStore:completionHandler:)];
}

static RetainPtr<TestWKWebView> setUpWebViewForFingerprintingTests(NSString *pageURLString, id<WKUIDelegate> uiDelegate, NSDictionary<NSString *, NSString *> *responseData,
    NSString *referrer = @"https://webkit.org", _WKWebsiteNetworkConnectionIntegrityPolicy policies = _WKWebsiteNetworkConnectionIntegrityPolicyNone, WKWebsiteDataStore *datastore = nil,
    BOOL enableResourceLoadStatistics = YES)
{
    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    for (_WKFeature *feature in WKPreferences._features) {
        if ([feature.key isEqualToString:@"ScriptTrackingPrivacyProtectionsEnabled"]
            || [feature.key isEqualToString:@"ScriptTrackingPrivacyNetworkRequestBlockingEnabled"]
            || [feature.key isEqualToString:@"ConsistentQueryParameterFilteringQuirkEnabled"])
            [[configuration preferences] _setEnabled:YES forFeature:feature];
    }

    RetainPtr dataStore = datastore ?: [WKWebsiteDataStore defaultDataStore];
    [dataStore _setResourceLoadStatisticsEnabled:enableResourceLoadStatistics];
    [configuration setWebsiteDataStore:dataStore.get()];
    [configuration setMediaTypesRequiringUserActionForPlayback:WKAudiovisualMediaTypeNone];
    [[configuration defaultWebpagePreferences] _setNetworkConnectionIntegrityPolicy:policies];

    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    [handler setStartURLSchemeTaskHandler:[responseData = retainPtr(responseData)](WKWebView *, id<WKURLSchemeTask> task) {
        NSURL *requestedURL = task.request.URL;
        NSString *result = [responseData objectForKey:requestedURL.absoluteString] ?: @"";
        if (!result) {
            [task didFailWithError:[NSError errorWithDomain:@"TestWebKitAPI" code:1 userInfo:nil]];
            return;
        }

        NSString *pathExtension = requestedURL.pathExtension;
        NSString *type = @"text/plain";
        if ([pathExtension isEqualToString:@"js"])
            type = @"text/javascript";
        else if ([pathExtension isEqualToString:@"html"])
            type = @"text/html";
        else if ([pathExtension isEqualToString:@"jpg"])
            type = @"image/jpg";
        RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:requestedURL MIMEType:type expectedContentLength:[result length] textEncodingName:nil]);
        [task didReceiveResponse:response.get()];
        if ([pathExtension isEqualToString:@"jpg"])
            [task didReceiveData:adoptNS([[NSData alloc] initWithBase64EncodedString:result options:0]).get()];
        else
            [task didReceiveData:[result dataUsingEncoding:NSUTF8StringEncoding]];
        [task didFinish];
    }];

    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"test"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 300) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate];
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];

    if (trackingPreventionContentRuleListBlockedHosts || trackingPreventionContentRuleListNeedsReset) {
        installTrackingPreventionContentRuleList(dataStore.get(), trackingPreventionContentRuleListBlockedHosts.get() ?: @[ unusedBlockedHost ]);
        trackingPreventionContentRuleListNeedsReset = !!trackingPreventionContentRuleListBlockedHosts;
    }

    if (!pageURLString)
        return webView;

    RetainPtr finalRequest = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:pageURLString]];

    if (referrer)
        [finalRequest setValue:referrer forHTTPHeaderField:@"referer"];

    [webView synchronouslyLoadRequest:finalRequest.get()];

    return webView;
}

static RetainPtr<TestWKWebView> setUpWebViewForFingerprintingTests(NSString *pageURLString, NSDictionary<NSString *, NSString *> *responseData,
    NSString *referrer = @"https://webkit.org", _WKWebsiteNetworkConnectionIntegrityPolicy policies = _WKWebsiteNetworkConnectionIntegrityPolicyNone)
{
    return setUpWebViewForFingerprintingTests(pageURLString, nil, responseData, referrer, policies);
}

static RetainPtr<TestWKWebView> setUpWebViewForFingerprintingTests(NSString *pageURLString, WKWebsiteDataStore *datastore)
{
    return setUpWebViewForFingerprintingTests(pageURLString, nil, @{ }, nil, _WKWebsiteNetworkConnectionIntegrityPolicyNone, datastore);
}

static RetainPtr<TestWKWebView> setUpWebViewForFingerprintingTests(NSString *pageURLString, WKWebsiteDataStore *datastore, BOOL enableResourceLoadStatistics)
{
    return setUpWebViewForFingerprintingTests(pageURLString, nil, @{ }, nil, _WKWebsiteNetworkConnectionIntegrityPolicyNone, datastore, enableResourceLoadStatistics);
}

static NSString *getBundleResourceAsText(NSString *filename, NSString *extension)
{
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:filename withExtension:extension];
    return [NSString stringWithContentsOfURL:url encoding:NSUTF8StringEncoding error:nil];
}

static constexpr auto simpleIndexHTML = R"markup(
    <!DOCTYPE html>
    <html>
        <head>
            <script src="test://top-domain.org/script.js"></script>
        </head>
        <body>
            <script src="test://tainted.example/script.js"></script>
            <script src="test://pure.com/script.js"></script>
        </body>
    </html>
)markup"_s;

static constexpr auto formFieldIndexHTML = R"markup(
    <!DOCTYPE html>
    <html>
        <head>
            <script src="test://top-domain.org/script.js"></script>
        </head>
        <body>
            <div id="bodyTop">Welcome</div>
            <form>
                <input type="email" name="emailField" id="emailField" value="emailFieldValue" placeholder="my.email@example.com">
                <input type="text" name="textField" id="textField" value="textFieldValue">
                <input type="date" name="dateField" id="dateField" value="1999-12-31">
                <input type="file" name="fileField" id="fileField" value="C:\fakepath\fileFieldValue">
                <input type="month" name="monthField" id="monthField" value="1999-12">
                <input type="password" name="passwordField" id="passwordField" value="passwordFieldValue" placeholder="super_dooper_s3cure">
                <input type="search" name="searchField" id="searchField" value="searchFieldValue">
                <input type="tel" name="telField" id="telField" value="telFieldValue">
                <input type="time" name="timeField" id="timeField" value="00:00:00">
                <input type="url" name="urlField" id="urlField" value="urlFieldValue">
                <input type="week" name="weekField" id="weekField" value="1999-W52">
            </form>
            <textarea id="textAreaField">Text Area</textarea>
            <select name="selectField" id="selectField">
                <option value="Primary"></option>
            </select>
            <script src="test://tainted.example/script.js"></script>
            <script src="test://pure.com/script.js"></script>
        </body>
    </html>
)markup"_s;

TEST(ScriptTrackingPrivacyTests, Referrer)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html", @{
        @"test://top-domain.org/index.html" : simpleIndexHTML.createNSString().autorelease(),
        @"test://pure.com/script.js" : @"window.referrerForPureScript = document.referrer;",
        @"test://tainted.example/script.js" : @"window.referrerForTaintedScript = document.referrer;"
    });

    EXPECT_WK_STREQ("https://webkit.org/", [webView stringByEvaluatingJavaScript:@"window.referrerForPureScript"]);
    EXPECT_WK_STREQ("", [webView stringByEvaluatingJavaScript:@"window.referrerForTaintedScript"]);
}

TEST(ScriptTrackingPrivacyTests, QueryParameters)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html?uid=Hv9U23Hfco08", @{
        @"test://top-domain.org/index.html?uid=Hv9U23Hfco08" : simpleIndexHTML.createNSString().autorelease(),
        @"test://pure.com/script.js" : @"window.urlForPureScript = document.URL;",
        @"test://tainted.example/script.js" : @"window.urlForTaintedScript = document.URL;"
    });

    EXPECT_WK_STREQ("test://top-domain.org/index.html?uid=Hv9U23Hfco08", [webView stringByEvaluatingJavaScript:@"window.urlForPureScript"]);
    EXPECT_WK_STREQ("test://top-domain.org/index.html", [webView stringByEvaluatingJavaScript:@"window.urlForTaintedScript"]);
}

TEST(ScriptTrackingPrivacyTests, ConsistentQueryParameters)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    auto simpleConsistentIndexHTML = makeStringByReplacingAll(simpleIndexHTML, "tainted.example"_s, "consistentQueryParameterFiltering.internal"_s);

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html?uid=Hv9U23Hfco08", @{
        @"test://top-domain.org/index.html?uid=Hv9U23Hfco08" : simpleConsistentIndexHTML.createNSString().autorelease(),
        @"test://pure.com/script.js" : @"window.urlForPureScript = document.URL;",
        @"test://consistentQueryParameterFiltering.internal/script.js" : @"window.urlFor3PScript = document.URL;"
    });

    EXPECT_WK_STREQ("test://top-domain.org/index.html?uid=Hv9U23Hfco08", [webView stringByEvaluatingJavaScript:@"window.urlForPureScript"]);
    EXPECT_WK_STREQ("test://top-domain.org/index.html", [webView stringByEvaluatingJavaScript:@"window.urlFor3PScript"]);
}

TEST(ScriptTrackingPrivacyTests, Canvas2D)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };

    NSString *addHashScriptSource = @"fullCanvasHash().then(hash => {"
        "    if (window.hashes)"
        "        window.hashes.push(hash);"
        "    else"
        "        window.hashes = [hash];"
        "})";

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html", @{
        @"test://top-domain.org/index.html" : simpleIndexHTML.createNSString().autorelease(),
        @"test://top-domain.org/script.js" : getBundleResourceAsText(@"canvas-fingerprinting", @"js"),
        @"test://pure.com/script.js" : addHashScriptSource,
        @"test://tainted.example/script.js" : addHashScriptSource,
    });

    RetainPtr<NSArray> hashes;
    Util::waitForConditionWithLogging([&] -> bool {
        hashes = [webView objectByEvaluatingJavaScript:@"window.hashes || []"];
        return [hashes count] == 2;
    }, 10, @"Timed out while computing hashes.");

    BOOL hashesAreEqual = [[hashes firstObject] isEqual:[hashes lastObject]];
    EXPECT_FALSE(hashesAreEqual);
    if (hashesAreEqual)
        NSLog(@"FAIL: Expected hashes to be different: %@", [hashes firstObject]);
}

TEST(ScriptTrackingPrivacyTests, Canvas2DColorSpace)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html", @{
        @"test://top-domain.org/index.html" : simpleIndexHTML.createNSString().autorelease(),
        @"test://top-domain.org/script.js" : getBundleResourceAsText(@"canvas-fingerprinting", @"js"),
        @"test://pure.com/script.js" : @"window.colorSpaceForPureScript = getImageDataColorSpace('display-p3');",
        @"test://tainted.example/script.js" : @"window.colorSpaceForTaintedScript = getImageDataColorSpace('display-p3');",
    });

    EXPECT_WK_STREQ("display-p3", [webView stringByEvaluatingJavaScript:@"window.colorSpaceForPureScript"]);
    EXPECT_WK_STREQ("display-p3", [webView stringByEvaluatingJavaScript:@"window.colorSpaceForTaintedScript"]);
}

TEST(ScriptTrackingPrivacyTests, AudioSamples)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };

    NSString *addHashScriptSource = @"testOscillatorCompressorAnalyzer().then(hash => {"
        "    if (window.hashes)"
        "        window.hashes.push(hash);"
        "    else"
        "        window.hashes = [hash];"
        "})";

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html", @{
        @"test://top-domain.org/index.html" : simpleIndexHTML.createNSString().autorelease(),
        @"test://top-domain.org/script.js" : getBundleResourceAsText(@"audio-fingerprinting", @"js"),
        @"test://pure.com/script.js" : addHashScriptSource,
        @"test://tainted.example/script.js" : addHashScriptSource,
    });

    RetainPtr<NSArray> hashes;
    Util::waitForConditionWithLogging([&] -> bool {
        hashes = [webView objectByEvaluatingJavaScript:@"window.hashes || []"];
        return [hashes count] == 2;
    }, 10, @"Timed out while computing hashes.");

    BOOL hashesAreEqual = [[hashes firstObject] isEqual:[hashes lastObject]];
    EXPECT_FALSE(hashesAreEqual);
    if (hashesAreEqual)
        NSLog(@"FAIL: Expected hashes to be different: %@", [hashes firstObject]);
}

TEST(ScriptTrackingPrivacyTests, ScreenMetrics)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };
#if PLATFORM(IOS_FAMILY)
    IPadUserInterfaceSwizzler userInterfaceSwizzler;
#endif

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
#if PLATFORM(MAC)
    [uiDelegate setGetWindowFrameWithCompletionHandler:^(WKWebView *view, void(^completionHandler)(CGRect)) {
        CGRect viewBounds = view.bounds;
        viewBounds.origin = CGPointMake(10, 10);
        viewBounds.size.width += 10;
        viewBounds.size.height += 10;
        completionHandler(viewBounds);
    }];
#endif // PLATFORM(MAC)

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html", uiDelegate.get(), @{
        @"test://top-domain.org/index.html" : simpleIndexHTML.createNSString().autorelease(),
        @"test://pure.com/script.js" : @"window.pureInfo = { screenX, screenY, 'screen.width': screen.width, 'screen.height': screen.height, outerWidth, outerHeight }",
        @"test://tainted.example/script.js" : @"window.taintedInfo = { screenX, screenY, 'screen.width': screen.width, 'screen.height': screen.height, outerWidth, outerHeight }"
    });

    NSDictionary<NSString *, NSNumber *> *pureInfo = [webView objectByEvaluatingJavaScript:@"window.pureInfo"];
    NSDictionary<NSString *, NSNumber *> *taintedInfo = [webView objectByEvaluatingJavaScript:@"window.taintedInfo"];
#if PLATFORM(MAC)
    for (NSString *key in pureInfo)
        EXPECT_FALSE([pureInfo[key] isEqual:taintedInfo[key]]);
#else
    UNUSED_PARAM(pureInfo);
#endif
    auto innerWidth = [[webView objectByEvaluatingJavaScript:@"innerWidth"] intValue];
    auto innerHeight = [[webView objectByEvaluatingJavaScript:@"innerHeight"] intValue];
    EXPECT_EQ(0, [taintedInfo[@"screenX"] intValue]);
    EXPECT_EQ(0, [taintedInfo[@"screenY"] intValue]);
    EXPECT_EQ(innerWidth, [taintedInfo[@"screen.width"] intValue]);
    EXPECT_EQ(innerHeight, [taintedInfo[@"screen.height"] intValue]);
    EXPECT_EQ(innerWidth, [taintedInfo[@"outerWidth"] intValue]);
    EXPECT_EQ(innerHeight, [taintedInfo[@"outerHeight"] intValue]);
}

TEST(ScriptTrackingPrivacyTests, ScriptWrittenCookies)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };

    auto makeScriptSource = ^(NSString *pureOrTainted) {
        return [NSString stringWithFormat:@"(function () {"
            "    const date = new Date;"
            "    date.setMonth(date.getMonth() + 1);" // Expire after 1 month.
            "    document.cookie = `%@=%@Value; expires=${date.toUTCString()}`;"
            "})()", pureOrTainted, pureOrTainted];
    };

    RetainPtr webView = setUpWebViewForFingerprintingTests(nil, @{
        @"test://pure.com/script.js" : makeScriptSource(@"pure"),
        @"test://tainted.example/script.js" : makeScriptSource(@"tainted"),
    }, nil, _WKWebsiteNetworkConnectionIntegrityPolicyEnabled);

    RetainPtr dataStore = [[webView configuration] websiteDataStore];
    [dataStore deleteAllCookiesAndLocalStorage];

    RetainPtr request = [NSURLRequest requestWithURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView synchronouslyLoadSimulatedRequest:request.get() responseHTMLString:simpleIndexHTML.createNSString().autorelease()];

    BOOL foundPureCookie = NO;
    BOOL foundTaintedCookie = NO;
    RetainPtr currentTime = [NSDate date];
    static constexpr auto oneDayAndTenMinutes = 24_h + 10_min;

    RetainPtr allCookies = [dataStore allCookies];
    for (NSHTTPCookie *cookie in allCookies.get()) {
        NSString *cookieName = cookie.name;
        NSString *cookieValue = cookie.value;
        auto secondsUntilExpiry = [cookie.expiresDate timeIntervalSinceDate:currentTime.get()];
        if ([cookieName isEqualToString:@"tainted"]) {
            foundTaintedCookie = YES;
            EXPECT_LT(secondsUntilExpiry, oneDayAndTenMinutes.seconds());
            EXPECT_WK_STREQ("taintedValue", cookieValue);
            continue;
        }

        if ([cookieName isEqualToString:@"pure"]) {
            foundPureCookie = YES;
            EXPECT_GT(secondsUntilExpiry, oneDayAndTenMinutes.seconds());
            EXPECT_WK_STREQ("pureValue", cookieValue);
            continue;
        }
    }
    EXPECT_TRUE(foundPureCookie);
    EXPECT_TRUE(foundTaintedCookie);
}

TEST(ScriptTrackingPrivacyTests, LocalStorage)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };

    auto makeScriptSource = ^(NSString *pureOrTainted) {
        return [NSString stringWithFormat:@"localStorage.setItem('%@', 'foo'); window.%@Item = localStorage.getItem('%@')", pureOrTainted, pureOrTainted, pureOrTainted];
    };

    RetainPtr webView = setUpWebViewForFingerprintingTests(nil, @{
        @"test://pure.com/script.js" : makeScriptSource(@"pure"),
        @"test://tainted.example/script.js" : makeScriptSource(@"tainted"),
    }, nil, _WKWebsiteNetworkConnectionIntegrityPolicyEnabled);

    RetainPtr dataStore = [[webView configuration] websiteDataStore];
    [dataStore deleteAllCookiesAndLocalStorage];

    RetainPtr request = [NSURLRequest requestWithURL:[NSURL URLWithString:@"http://webkit.org"]];
    [webView synchronouslyLoadSimulatedRequest:request.get() responseHTMLString:simpleIndexHTML.createNSString().autorelease()];

    EXPECT_WK_STREQ("", [webView stringByEvaluatingJavaScript:@"localStorage.getItem('tainted') || ''"]);
    EXPECT_WK_STREQ("foo", [webView stringByEvaluatingJavaScript:@"window.pureItem || ''"]);
    EXPECT_WK_STREQ("", [webView stringByEvaluatingJavaScript:@"window.taintedItem || ''"]);
}

TEST(ScriptTrackingPrivacyTests, HardwareConcurrency)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html", @{
        @"test://top-domain.org/index.html" : simpleIndexHTML.createNSString().autorelease(),
        @"test://other-domain.org/index.html" : simpleIndexHTML.createNSString().autorelease(),
        @"test://pure.com/script.js" : @"window.pureValue = navigator.hardwareConcurrency",
        @"test://tainted.example/script.js" : @"window.taintedValue = navigator.hardwareConcurrency",
    });

    auto taintedValue = [&] {
        return [[webView objectByEvaluatingJavaScript:@"window.taintedValue"] intValue];
    };

    auto load = [&](NSString *urlString) {
        [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:urlString]]];
    };

    auto pureValue = [[webView objectByEvaluatingJavaScript:@"window.pureValue"] intValue];
    EXPECT_TRUE(pureValue == 4 || pureValue == 8);

    auto valueForTopDomain = taintedValue();
    EXPECT_TRUE(valueForTopDomain == 4 || valueForTopDomain == 8);

    load(@"test://other-domain.org/index.html");
    auto valueForOtherDomain = taintedValue();
    EXPECT_TRUE(valueForOtherDomain == 4 || valueForOtherDomain == 8);
    EXPECT_NE(valueForTopDomain, valueForOtherDomain);

    load(@"test://other-domain.org/index.html");
    EXPECT_EQ(valueForOtherDomain, taintedValue());

    load(@"test://top-domain.org/index.html");
    EXPECT_EQ(valueForTopDomain, taintedValue());
}

TEST(ScriptTrackingPrivacyTests, SpeechSynthesisGetVoices)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html", @{
        @"test://top-domain.org/index.html" : simpleIndexHTML.createNSString().autorelease(),
        @"test://top-domain.org/script.js" : @"internals.enableMockSpeechSynthesizer()",
        @"test://pure.com/script.js" : @"window.pureNumberOfVoices = speechSynthesis.getVoices().length",
        @"test://tainted.example/script.js" : @"window.taintedNumberOfVoices = speechSynthesis.getVoices().length",
    });

    auto pureNumberOfVoices = [[webView objectByEvaluatingJavaScript:@"window.pureNumberOfVoices"] unsignedIntValue];
    EXPECT_EQ(pureNumberOfVoices, 3u);

    auto taintedNumberOfVoices = [[webView objectByEvaluatingJavaScript:@"window.taintedNumberOfVoices"] unsignedIntValue];
    EXPECT_EQ(taintedNumberOfVoices, 0u);
}

TEST(ScriptTrackingPrivacyTests, DirectFormFieldAccess)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };

    const auto expectedPureValue = [](const auto& field) {
        if (field == "dateField"_s)
            return "1999-12-31"_str;
        if (field == "monthField"_s)
            return "1999-12"_str;
        if (field == "timeField"_s)
            return "00:00:00"_str;
        if (field == "weekField"_s)
            return "1999-W52"_str;
        if (field == "textAreaField"_s)
            return "Text Area"_str;
        if (field == "textAreaInput"_s)
            return "text value"_str;
        if (field == "selectField"_s)
            return "Primary"_str;
        if (field == "fileField"_s)
            return emptyString();
        return makeString(field, "Value"_s);
    };

    auto makeScriptSource = ^(NSString *pureOrTainted) {
        return [NSString stringWithFormat:@"var %@InputElements = document.querySelectorAll(\"input\");"
            "var %@InputElementsValues = [];"
            "%@InputElements.forEach((e) => %@InputElementsValues.push(e.value));"
            "var %@BodyTopGetElementByIdInnerHTML = document.getElementById(\"bodyTop\")?.innerHTML;"
            "var %@EmailInputGetElementByIdValue = document.getElementById(\"emailField\")?.value;"
            "var %@TextInputGetElementByIdValue = document.getElementById(\"textField\")?.value;"
            "var %@DateInputGetElementByIdValue = document.getElementById(\"dateField\")?.value;"
            "var %@TextAreaGetElementByIdValue = document.getElementById(\"textAreaField\")?.value;"
            "var %@SelectGetElementByIdValue = document.getElementById(\"selectField\")?.value;"
            "var %@TextAreaInput = document.createElement(\"textarea\");"
            "%@TextAreaInput.id = \"%@TextAreaInput\";"
            "%@TextAreaInput.value = \"%s\";"
            "document.body.appendChild(%@TextAreaInput);"
            "var %@TextAreaInputValue = %@TextAreaInput.value;"
            "function %@GetElementValueById(id) { return document.getElementById(id)?.value; }"
            , pureOrTainted, pureOrTainted, pureOrTainted, pureOrTainted, pureOrTainted, pureOrTainted, pureOrTainted, pureOrTainted, pureOrTainted
            , pureOrTainted, pureOrTainted, pureOrTainted, pureOrTainted, pureOrTainted, makeUTF8CString(expectedPureValue("textAreaInput"_s)).legacyCStringPointer()
            , pureOrTainted, pureOrTainted, pureOrTainted, pureOrTainted];
    };

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html", @{
        @"test://top-domain.org/index.html" : formFieldIndexHTML.createNSString().autorelease(),
        @"test://pure.com/script.js" : makeScriptSource(@"pure"),
        @"test://tainted.example/script.js" : makeScriptSource(@"tainted"),
    }, @"https://webkit.org", _WKWebsiteNetworkConnectionIntegrityPolicyEnabled);

    Vector formFields { {
        "emailField"_s
        , "textField"_s
        , "dateField"_s
        , "fileField"_s
        , "monthField"_s
        , "passwordField"_s
        , "searchField"_s
        , "telField"_s
        , "timeField"_s
        , "urlField"_s
        , "weekField"_s
        , "textAreaField"_s
        , "selectField"_s } };

    auto pureNumberInputElements = [[webView objectByEvaluatingJavaScript:@"pureInputElementsValues.length"] unsignedIntValue];
    EXPECT_EQ(pureNumberInputElements, 11u);
    for (size_t i = 0; i < pureNumberInputElements; ++i) {
        auto pureInputValue = [webView stringByEvaluatingJavaScript:[NSString stringWithFormat:@"pureInputElementsValues[%zu]", i]];
        EXPECT_WK_STREQ(pureInputValue, expectedPureValue(formFields[i]));
    }

    auto pureBodyTopInputGetElementById = [webView stringByEvaluatingJavaScript:@"pureBodyTopGetElementByIdInnerHTML"];
    EXPECT_WK_STREQ(pureBodyTopInputGetElementById, "Welcome"_s);
    auto pureEmailInputGetElementById = [webView stringByEvaluatingJavaScript:@"pureEmailInputGetElementByIdValue"];
    EXPECT_WK_STREQ(pureEmailInputGetElementById, expectedPureValue("emailField"_s));
    auto pureTextInputGetElementById = [webView stringByEvaluatingJavaScript:@"pureTextInputGetElementByIdValue"];
    EXPECT_WK_STREQ(pureTextInputGetElementById, expectedPureValue("textField"_s));
    auto pureDateInputGetElementById = [webView stringByEvaluatingJavaScript:@"pureDateInputGetElementByIdValue"];
    EXPECT_WK_STREQ(pureDateInputGetElementById, expectedPureValue("dateField"_s));
    auto pureTextAreaGetElementById = [webView stringByEvaluatingJavaScript:@"pureTextAreaGetElementByIdValue"];
    EXPECT_WK_STREQ(pureTextAreaGetElementById, expectedPureValue("textAreaField"_s));
    auto pureSelectGetElementById = [webView stringByEvaluatingJavaScript:@"pureSelectGetElementByIdValue"];
    EXPECT_WK_STREQ(pureSelectGetElementById, expectedPureValue("selectField"_s));
    auto pureTextAreaInputValue = [webView stringByEvaluatingJavaScript:@"pureTextAreaInputValue"];
    EXPECT_WK_STREQ(pureTextAreaInputValue, expectedPureValue("textAreaInput"_s));
    auto pureFunctionTextAreaInputValue = [webView stringByEvaluatingJavaScript:@"pureGetElementValueById(\"pureTextAreaInput\")"];
    EXPECT_WK_STREQ(pureFunctionTextAreaInputValue, expectedPureValue("textAreaInput"_s));

    auto taintedNumberInputElements = [[webView objectByEvaluatingJavaScript:@"taintedInputElements.length"] unsignedIntValue];
    EXPECT_EQ(taintedNumberInputElements, 11u);

    for (size_t i = 0; i < taintedNumberInputElements; ++i) {
        auto taintedInputValue = [webView stringByEvaluatingJavaScript:[NSString stringWithFormat:@"taintedInputElementsValues[%zu]", i]];
        EXPECT_WK_STREQ(taintedInputValue, emptyString());
    }

    auto taintedBodyTopInputGetElementById = [webView stringByEvaluatingJavaScript:@"taintedBodyTopGetElementByIdInnerHTML"];
    EXPECT_WK_STREQ(taintedBodyTopInputGetElementById, "Welcome"_s);
    auto taintedEmailInputGetElementById = [webView stringByEvaluatingJavaScript:@"taintedEmailInputGetElementByIdValue"];
    EXPECT_WK_STREQ(taintedEmailInputGetElementById, emptyString());
    auto taintedTextInputGetElementById = [webView stringByEvaluatingJavaScript:@"taintedTextInputGetElementByIdValue"];
    EXPECT_WK_STREQ(taintedTextInputGetElementById, emptyString());
    auto taintedDateInputGetElementById = [webView stringByEvaluatingJavaScript:@"taintedDateInputGetElementByIdValue"];
    EXPECT_WK_STREQ(taintedDateInputGetElementById, emptyString());
    auto taintedTextAreaGetElementById = [webView stringByEvaluatingJavaScript:@"taintedTextAreaGetElementByIdValue"];
    EXPECT_WK_STREQ(taintedTextAreaGetElementById, emptyString());
    auto taintedSelectGetElementById = [webView stringByEvaluatingJavaScript:@"taintedSelectGetElementByIdValue"];
    EXPECT_WK_STREQ(taintedSelectGetElementById, emptyString());

    auto taintedTextAreaInputValue = [webView stringByEvaluatingJavaScript:@"taintedTextAreaInputValue"];
    EXPECT_WK_STREQ(taintedTextAreaInputValue, expectedPureValue("textAreaInput"_s));
    auto taintedFunctionTaintedTextAreaInputValue = [webView stringByEvaluatingJavaScript:@"taintedGetElementValueById(\"taintedTextAreaInput\")"];
    EXPECT_WK_STREQ(taintedFunctionTaintedTextAreaInputValue, expectedPureValue("textAreaInput"_s));
    auto taintedFunctionPureTextAreaInputValue = [webView stringByEvaluatingJavaScript:@"taintedGetElementValueById(\"pureTextAreaInput\")"];
    EXPECT_WK_STREQ(taintedFunctionPureTextAreaInputValue, emptyString());

    [webView objectByEvaluatingJavaScript:@"document.getElementById(\"taintedTextAreaInput\").focus()"];
    [webView _synchronouslyExecuteEditCommand:@"InsertText" argument:@"user input"];

    taintedFunctionTaintedTextAreaInputValue = [webView stringByEvaluatingJavaScript:@"taintedGetElementValueById(\"taintedTextAreaInput\")"];
    EXPECT_WK_STREQ(taintedFunctionTaintedTextAreaInputValue, emptyString());

    auto pureFunctionTaintedTextAreaInputValue = [webView stringByEvaluatingJavaScript:@"pureGetElementValueById(\"taintedTextAreaInput\")"];
    EXPECT_WK_STREQ(pureFunctionTaintedTextAreaInputValue, "text valueuser input"_s);
}

TEST(ScriptTrackingPrivacyTests, ScriptAccessCategories)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler {
        @[ @"tainted.example" ],
        { WPScriptAccessCategoryFormControls | WPScriptAccessCategoryQueryParameters }
    };

    auto makeTestScript = ^(NSString *pureOrTainted) {
        return [NSString stringWithFormat:@"(function() {"
            "  window.%@NumberOfVoices = speechSynthesis.getVoices().length;"
            "  window.%@TextFieldValue = document.getElementById('textField').value;"
            "})()", pureOrTainted, pureOrTainted];
    };

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html", @{
        @"test://top-domain.org/index.html" : formFieldIndexHTML.createNSString().autorelease(),
        @"test://top-domain.org/script.js" : @"internals.enableMockSpeechSynthesizer()",
        @"test://pure.com/script.js" : makeTestScript(@"pure"),
        @"test://tainted.example/script.js" : makeTestScript(@"tainted"),
    }, nil, _WKWebsiteNetworkConnectionIntegrityPolicyEnabled);

    RetainPtr pureTextFieldValue = [webView stringByEvaluatingJavaScript:@"window.pureTextFieldValue"];
    EXPECT_WK_STREQ(pureTextFieldValue.get(), @"textFieldValue");

    RetainPtr taintedTextFieldValue = [webView stringByEvaluatingJavaScript:@"window.taintedTextFieldValue"];
    EXPECT_WK_STREQ(taintedTextFieldValue.get(), @"textFieldValue");

    auto pureNumberOfVoices = [[webView objectByEvaluatingJavaScript:@"window.pureNumberOfVoices"] intValue];
    EXPECT_EQ(pureNumberOfVoices, 3);

    auto taintedNumberOfVoices = [[webView objectByEvaluatingJavaScript:@"window.taintedNumberOfVoices"] intValue];
    EXPECT_EQ(taintedNumberOfVoices, 0);
}

TEST(ScriptTrackingPrivacyTests, ScriptAccessCategoriesAppendTaintedInlineScript)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler {
        @[ @"tainted.example" ],
        { WPScriptAccessCategoryFormControls | WPScriptAccessCategoryQueryParameters }
    };

    static constexpr auto testHTML = R"markup(
        <!DOCTYPE html>
        <html>
            <head><script src="test://top-domain.org/script.js"></script></head>
            <body>
                <input type="text" id="textField" value="textFieldValue">
                <script src="test://tainted.example/script.js"></script>
            </body>
        </html>
    )markup"_s;

    auto taintedAppendScript = @"(function() {"
        "  var script = document.createElement('script');"
        "  script.textContent = 'window.appendedNumberOfVoices = speechSynthesis.getVoices().length; window.appendedTextFieldValue = document.getElementById(\"textField\").value;';"
        "  document.body.appendChild(script);"
        "})()";

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html", @{
        @"test://top-domain.org/index.html" : testHTML.createNSString().autorelease(),
        @"test://top-domain.org/script.js" : @"internals.enableMockSpeechSynthesizer()",
        @"test://tainted.example/script.js" : taintedAppendScript,
    }, nil, _WKWebsiteNetworkConnectionIntegrityPolicyEnabled);

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.appendedNumberOfVoices"] intValue], 0);
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"window.appendedTextFieldValue"], @"textFieldValue");
}

TEST(ScriptTrackingPrivacyTests, ScriptAccessCategoriesWithTimeout)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler {
        @[ @"tainted.example" ],
        { WPScriptAccessCategoryFormControls | WPScriptAccessCategoryQueryParameters }
    };

    static constexpr auto testHTML = R"markup(
        <!DOCTYPE html>
        <html>
            <head><script src="test://top-domain.org/script.js"></script></head>
            <body>
                <input type="text" id="textField" value="textFieldValue">
                <script src="test://tainted.example/script.js"></script>
            </body>
        </html>
    )markup"_s;

    auto taintedTimeoutScript = @"(function() {"
        "  setTimeout(function() {"
        "    window.taintedNumberOfVoices = speechSynthesis.getVoices().length;"
        "    window.taintedTextFieldValue = document.getElementById('textField').value;"
        "  }, 0);"
        "})()";

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"test://top-domain.org/index.html", @{
        @"test://top-domain.org/index.html" : testHTML.createNSString().autorelease(),
        @"test://top-domain.org/script.js" : @"internals.enableMockSpeechSynthesizer()",
        @"test://tainted.example/script.js" : taintedTimeoutScript,
    }, nil, _WKWebsiteNetworkConnectionIntegrityPolicyEnabled);

    Util::waitForConditionWithLogging([&] -> bool {
        return ![[webView objectByEvaluatingJavaScript:@"window.taintedNumberOfVoices"] isEqual:[NSNull null]];
    }, 5, @"Timed out waiting for setTimeout callback.");

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.taintedNumberOfVoices"] intValue], 0);
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"window.taintedTextFieldValue"], @"textFieldValue");
}

TEST(ScriptTrackingPrivacyTests, SameSiteFetchNotBlocked)
{
    if (!supportsFingerprintingScriptRequests() || !supportsTrackingPreventionContentRuleListRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };
    TrackingPreventionContentRuleListSwizzler ruleListSwizzler { @[ @"tainted.example" ] };

    static constexpr auto taintedSiteIndexHTML = R"markup(
        <!DOCTYPE html>
        <html>
            <body>
                <script src="http://tainted.example/script.js"></script>
            </body>
        </html>
    )markup"_s;

    auto server = HTTPServer(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);

            if (path.endsWith("/script.js"_s)) {
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/javascript"_s } },
                    "async function doFetch() {"
                    "  try {"
                    "    const response = await fetch('http://tainted.example/data.json');"
                    "    const data = await response.text();"
                    "    window.fetchResult = 'success: ' + data;"
                    "  } catch (e) {"
                    "    window.fetchResult = 'error: ' + e.message;"
                    "  }"
                    "}"
                    "doFetch();"_s).serialize());
                continue;
            }
            if (path.endsWith("/index.html"_s)) {
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s } }, String { taintedSiteIndexHTML }).serialize());
                continue;
            }
            if (path.endsWith("/data.json"_s)) {
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/plain"_s } }, "{\"value\": 42}"_s).serialize());
                continue;
            }

            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::Http);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPProxyPort: @(server.port())
    }];

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"http://tainted.example/index.html", dataStore.get());

    Util::waitForConditionWithLogging([&] -> bool {
        return [[webView stringByEvaluatingJavaScript:@"window.fetchResult || ''"] length] > 0;
    }, 10, @"Timed out waiting for fetch result.");

    RetainPtr fetchResult = [webView stringByEvaluatingJavaScript:@"window.fetchResult"];
    EXPECT_TRUE([fetchResult hasPrefix:@"success:"]);
}

TEST(ScriptTrackingPrivacyTests, MainFrameNavigationNotBlocked)
{
    if (!supportsFingerprintingScriptRequests() || !supportsTrackingPreventionContentRuleListRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };
    TrackingPreventionContentRuleListSwizzler ruleListSwizzler { @[ @"tainted.example" ] };

    bool receivedNavigationRequest = false;

    auto server = HTTPServer(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);

            if (path.endsWith("/script.js"_s)) {
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/javascript"_s } }, ""_s).serialize());
                continue;
            }
            if (path.contains("top-domain.org"_s) && path.endsWith("/index.html"_s)) {
                String document = makeStringByReplacingAll(String { simpleIndexHTML }, "test://"_s, "http://"_s);
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s } }, document).serialize());
                continue;
            }
            if (path.contains("tainted.example"_s) && path.endsWith("/page.html"_s)) {
                receivedNavigationRequest = true;
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s } },
                    "<html><body><script>window.navigationResult = 'loaded';</script></body></html>"_s).serialize());
                continue;
            }

            co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/plain"_s } }, ""_s).serialize());
        }
    }, HTTPServer::Protocol::Http);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPProxyPort: @(server.port())
    }];

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);

    RetainPtr webView = setUpWebViewForFingerprintingTests(@"http://top-domain.org/index.html", dataStore.get());

    [webView evaluateJavaScript:@"window.location.href = 'http://tainted.example/page.html'" completionHandler:nil];

    Util::waitForConditionWithLogging([&] -> bool {
        return receivedNavigationRequest;
    }, 10, @"Timed out waiting for main frame navigation to tainted.example.");

    EXPECT_TRUE(receivedNavigationRequest);
}

static RetainPtr<NSString> crossSiteFetchResultToTrackerDomain(BOOL enableResourceLoadStatistics)
{
    FingerprintingScriptsRequestSwizzler swizzler { @[ @"tainted.example" ] };
    TrackingPreventionContentRuleListSwizzler ruleListSwizzler { @[ @"tainted.example" ] };

    auto server = HTTPServer(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);

            if (path.endsWith("/index.html"_s)) {
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s } },
                    "<!DOCTYPE html>"
                    "<html><body><script>"
                    "async function doFetch() {"
                    "  try {"
                    "    await fetch('http://tainted.example/data.json', { 'mode': 'no-cors' });"
                    "    window.fetchResult = 'success';"
                    "  } catch (e) {"
                    "    window.fetchResult = 'error: ' + e.message;"
                    "  }"
                    "}"
                    "doFetch();"
                    "</script></body></html>"_s).serialize());
                continue;
            }
            if (path.endsWith("/data.json"_s)) {
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/plain"_s } }, "{\"value\": 42}"_s).serialize());
                continue;
            }

            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::Http);

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPProxyPort: @(server.port())
    }];

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    RetainPtr webView = setUpWebViewForFingerprintingTests(@"http://top-domain.org/index.html", dataStore.get(), enableResourceLoadStatistics);

    Util::waitForConditionWithLogging([&] -> bool {
        return [[webView stringByEvaluatingJavaScript:@"window.fetchResult || ''"] length] > 0;
    }, 10, @"Timed out waiting for fetch result.");

    return [webView stringByEvaluatingJavaScript:@"window.fetchResult"];
}

TEST(ScriptTrackingPrivacyTests, CrossSiteFetchBlocked)
{
    if (!supportsFingerprintingScriptRequests() || !supportsTrackingPreventionContentRuleListRequests())
        return;

    EXPECT_TRUE([crossSiteFetchResultToTrackerDomain(YES) hasPrefix:@"error"]);
}

TEST(ScriptTrackingPrivacyTests, CrossSiteFetchNotBlockedWhenResourceLoadStatisticsDisabled)
{
    if (!supportsFingerprintingScriptRequests() || !supportsTrackingPreventionContentRuleListRequests())
        return;

    EXPECT_TRUE([crossSiteFetchResultToTrackerDomain(NO) hasPrefix:@"success"]);
}

static NSString * const cnameCloakedScriptHost = @"metrics.site-test.com";

static constexpr auto cnameCloakedIndexHTML = R"markup(
    <!DOCTYPE html>
    <html>
        <body>
            <script src="http://static.site-test.com/control.js"></script>
            <script src="http://metrics.site-test.com/script.js"></script>
        </body>
    </html>
)markup"_s;

class CNAMECloakedScriptTest {
    WTF_MAKE_NONCOPYABLE(CNAMECloakedScriptTest);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(CNAMECloakedScriptTest);
public:
    enum class DataStoreType : bool { Ephemeral, Persistent };

    CNAMECloakedScriptTest(DataStoreType dataStoreType = DataStoreType::Ephemeral)
        : m_server(HTTPServer::UseCoroutines::Yes, [this](Connection connection) -> ConnectionTask {
            while (1) {
                auto request = co_await connection.awaitableReceiveHTTPRequest();
                auto path = HTTPServer::parsePath(request);

                if (path.endsWith("/index.html"_s)) {
                    co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s }, { "Cache-Control"_s, "no-store"_s } }, String { cnameCloakedIndexHTML }).serialize());
                    continue;
                }
                if (path.endsWith("/control.js"_s)) {
                    co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/javascript"_s }, { "Cache-Control"_s, "no-store"_s } }, "window.referrerForControlScript = document.referrer;"_s).serialize());
                    continue;
                }
                if (path.endsWith("/script.js"_s)) {
                    m_cloakedScriptRequestCount++;
                    co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/javascript"_s }, { "Cache-Control"_s, "max-age=3600"_s } }, "window.referrerForCloakedScript = document.referrer;"_s).serialize());
                    continue;
                }

                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/plain"_s } }, ""_s).serialize());
            }
        }, HTTPServer::Protocol::Http)
    {
        RetainPtr storeConfiguration = [&] {
            if (dataStoreType == DataStoreType::Ephemeral)
                return adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);

            RetainPtr identifier = [NSUUID UUID];
            m_dataStoreIdentifier = identifier;
            return adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithIdentifier:identifier.get()]);
        }();
        [storeConfiguration setProxyConfiguration:@{
            (NSString *)kCFStreamPropertyHTTPProxyHost: @"127.0.0.1",
            (NSString *)kCFStreamPropertyHTTPProxyPort: @(m_server.port())
        }];
        m_dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    }

    ~CNAMECloakedScriptTest()
    {
        m_webView = nil;
        m_dataStore = nil;
        if (!m_dataStoreIdentifier)
            return;

        __block bool done = false;
        [WKWebsiteDataStore _removeDataStoreWithIdentifier:m_dataStoreIdentifier.get() completionHandler:^(NSError *) {
            done = true;
        }];
        Util::run(&done);
    }

    void setResolvedCNAMEChain(NSArray<NSString *> *chain)
    {
        __block bool done = false;
        [m_dataStore _setResolvedCNAMEChainForTesting:chain forHost:cnameCloakedScriptHost completionHandler:^{
            done = true;
        }];
        Util::run(&done);
    }

    void loadPage(BOOL enableTrackingPrevention = YES)
    {
        if (!m_webView)
            m_webView = setUpWebViewForFingerprintingTests(@"http://site-test.com/index.html", nil, @{ }, @"http://webkit.org/", _WKWebsiteNetworkConnectionIntegrityPolicyNone, m_dataStore.get(), enableTrackingPrevention);
        else {
            RetainPtr request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:@"http://site-test.com/index.html"]];
            [request setValue:@"http://webkit.org/" forHTTPHeaderField:@"referer"];
            [m_webView synchronouslyLoadRequest:request.get()];
        }

        Util::waitForConditionWithLogging([&] -> bool {
            return [[m_webView objectByEvaluatingJavaScript:@"typeof window.referrerForCloakedScript === 'string' && typeof window.referrerForControlScript === 'string'"] boolValue];
        }, 10, @"Timed out waiting for the scripts to run.");
    }

    void clearMemoryCache()
    {
        __block bool done = false;
        [m_dataStore removeDataOfTypes:[NSSet setWithObject:WKWebsiteDataTypeMemoryCache] modifiedSince:NSDate.distantPast completionHandler:^{
            done = true;
        }];
        Util::run(&done);
    }

    RetainPtr<NSString> referrerForControlScript() const { return [m_webView stringByEvaluatingJavaScript:@"window.referrerForControlScript"]; }
    RetainPtr<NSString> referrerForCloakedScript() const { return [m_webView stringByEvaluatingJavaScript:@"window.referrerForCloakedScript"]; }
    unsigned cloakedScriptRequestCount() const { return m_cloakedScriptRequestCount; }

private:
    unsigned m_cloakedScriptRequestCount { 0 };
    HTTPServer m_server;
    RetainPtr<NSUUID> m_dataStoreIdentifier;
    RetainPtr<WKWebsiteDataStore> m_dataStore;
    RetainPtr<TestWKWebView> m_webView;
};

TEST(ScriptTrackingPrivacyTests, CNAMECloakedScript)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"x.tracker-test.com" ] };

    CNAMECloakedScriptTest test;
    test.setResolvedCNAMEChain(@[ @"x.tracker-test.com", @"edge.cdn-test.net" ]);
    test.loadPage();

    EXPECT_WK_STREQ("http://webkit.org/", test.referrerForControlScript().get());
    EXPECT_WK_STREQ("", test.referrerForCloakedScript().get());
}

TEST(ScriptTrackingPrivacyTests, CNAMECloakedScriptTrackerInMiddleOfChain)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"x.tracker-test.com" ] };

    CNAMECloakedScriptTest test;
    test.setResolvedCNAMEChain(@[ @"site.alias-test.org", @"x.tracker-test.com", @"edge.cdn-test.net" ]);
    test.loadPage();

    EXPECT_WK_STREQ("http://webkit.org/", test.referrerForControlScript().get());
    EXPECT_WK_STREQ("", test.referrerForCloakedScript().get());
}

TEST(ScriptTrackingPrivacyTests, CNAMECloakedScriptUnlistedChain)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"x.tracker-test.com" ] };

    CNAMECloakedScriptTest test;
    test.setResolvedCNAMEChain(@[ @"site.alias-test.org", @"edge.cdn-test.net" ]);
    test.loadPage();

    EXPECT_WK_STREQ("http://webkit.org/", test.referrerForControlScript().get());
    EXPECT_WK_STREQ("http://webkit.org/", test.referrerForCloakedScript().get());
}

TEST(ScriptTrackingPrivacyTests, CNAMECloakedScriptWithoutScriptTrackingPrivacy)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"x.tracker-test.com" ] };

    CNAMECloakedScriptTest test;
    test.setResolvedCNAMEChain(@[ @"x.tracker-test.com", @"edge.cdn-test.net" ]);
    test.loadPage(NO);

    EXPECT_WK_STREQ("http://webkit.org/", test.referrerForControlScript().get());
    EXPECT_WK_STREQ("http://webkit.org/", test.referrerForCloakedScript().get());
}

TEST(ScriptTrackingPrivacyTests, CNAMECloakedScriptFromDiskCache)
{
    if (!supportsFingerprintingScriptRequests())
        return;

    FingerprintingScriptsRequestSwizzler swizzler { @[ @"x.tracker-test.com" ] };

    CNAMECloakedScriptTest test { CNAMECloakedScriptTest::DataStoreType::Persistent };
    test.setResolvedCNAMEChain(@[ @"x.tracker-test.com", @"edge.cdn-test.net" ]);
    test.loadPage();
    EXPECT_WK_STREQ("", test.referrerForCloakedScript().get());
    EXPECT_EQ(1u, test.cloakedScriptRequestCount());

    test.setResolvedCNAMEChain(@[ ]);
    test.clearMemoryCache();
    test.loadPage();

    EXPECT_EQ(1u, test.cloakedScriptRequestCount());
    EXPECT_WK_STREQ("http://webkit.org/", test.referrerForControlScript().get());
    EXPECT_WK_STREQ("", test.referrerForCloakedScript().get());
}

} // namespace TestWebKitAPI

#endif // ENABLE(SCRIPT_TRACKING_PRIVACY_PROTECTIONS)
