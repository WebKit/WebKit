/*
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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
#import "Helpers/cocoa/TestNSBundleExtras.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestProtocol.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "TestURLSchemeHandler.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/Utilities.h"
#import <WebKit/WKErrorPrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKScriptMessageHandler.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKDataTask.h>
#import <WebKit/_WKDataTaskDelegate.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <mach/mach_init.h>
#import <mach/mach_port.h>
#import <mach/task.h>
#import <mach/task_info.h>
#import <wtf/BlockPtr.h>
#import <wtf/MonotonicTime.h>
#import <wtf/RetainPtr.h>
#import <wtf/Scope.h>
#import <wtf/StdLibExtras.h>
#import <wtf/UUID.h>
#import <wtf/Vector.h>
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/MakeString.h>

#if ENABLE(IPC_TESTING_API) && PLATFORM(COCOA)

static constexpr auto auditTokenPageBytes = R"TESTRESOURCE(
<script src="coreipc.js"></script>
<script>
let auditTokenValues = null;
let auditTokenError = null;
async function fetchAuditToken()
{
    try {
        const CoreIPC = new CoreIPCClass();
        CoreIPC.Networking.NetworkConnectionToWebProcess.WebProcessAuditTokenForTesting(0, { }, reply => {
            auditTokenValues = Object.values(reply.auditTokenValues);
        });
    } catch (error) {
        auditTokenError = String(error);
    }
}
</script>
)TESTRESOURCE"_s;

TEST(NetworkProcess, WebProcessAuditToken)
{
    NSURL *coreIPCURL = [NSBundle.test_resourcesBundle URLForResource:@"coreipc" withExtension:@"js"];
    NSData *coreIPCData = [NSData dataWithContentsOfURL:coreIPCURL];

    TestWebKitAPI::HTTPServer server({
        { "/"_s, { auditTokenPageBytes } },
        { "/coreipc.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, coreIPCData } },
    });

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration _setAllowTestOnlyIPC:YES];
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"IPCTestingAPIEnabled"]) {
            [[configuration preferences] _setEnabled:YES forFeature:feature];
            break;
        }
    }
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadRequest:server.request("/"_s)];

    [webView evaluateJavaScript:@"fetchAuditToken()" completionHandler:nil];
    RetainPtr<NSArray<NSNumber *>> values;
    auto deadline = MonotonicTime::now() + 10_s;
    while (!values && MonotonicTime::now() < deadline) {
        TestWebKitAPI::Util::spinRunLoop(1);
        id result = [webView objectByEvaluatingJavaScript:@"auditTokenValues"];
        if ([result isKindOfClass:NSArray.class])
            values = result;
        else if (id error = [webView objectByEvaluatingJavaScript:@"auditTokenError"]) {
            if ([error isKindOfClass:NSString.class])
                FAIL() << "fetching the audit token failed: " << [error UTF8String];
        }
    }
    ASSERT_TRUE(values);

    // Relies on word 5 of the audit_token_t being the pid. If future occurrences
    // fail at this point, check if this has changed.
    ASSERT_GT([values count], 5u);
    EXPECT_EQ([[values objectAtIndex:5] intValue], [webView _webProcessIdentifier]);
}

#endif

#if ENABLE(IPC_TESTING_API) && ENABLE(SCRIPT_SOURCE_PROFILING) && PLATFORM(COCOA)

namespace {

enum ScriptSourceTypeForTesting { SourceTypeProgram = 0, SourceTypeEval = 1, SourceTypeFunction = 2, SourceTypeModule = 3 };

}

static void setAlwaysProfileScriptSources(bool alwaysProfile)
{
    __block bool done = false;
    [[WKWebsiteDataStore defaultDataStore] _setScriptSourceProfilingAlwaysProfileForTesting:alwaysProfile completionHandler:^{
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

static constexpr auto scriptProfilingIPCScript = R"TESTRESOURCE(
function fetchProfiledRecords()
{
    return new Promise(resolve => {
        const CoreIPC = new CoreIPCClass();
        CoreIPC.Networking.NetworkConnectionToWebProcess.ProfiledScriptSourcesForTesting(0, { }, reply => resolve(reply.recordsJSON));
    });
}
function reportForgedScript()
{
    const CoreIPC = new CoreIPCClass();
    CoreIPC.Networking.NetworkConnectionToWebProcess.ProfileScriptSources(0, {
        sources: [{ type: 0, sourceURL: 'https://alpha-test.com/forged.js', source: 'var FORGED_MARKER = 1;', originalSize: 22, pageURL: 'https://alpha-test.com/', frameURL: '' }]
    });
}
)TESTRESOURCE"_s;

static void setScriptSourceProfilingDefault(bool value)
{
    [[NSUserDefaults standardUserDefaults] setBool:value forKey:@"WebKitDebugScriptSourceProfilingEnabled"];
}

static void removeScriptSourceProfilingDefault()
{
    [[NSUserDefaults standardUserDefaults] removeObjectForKey:@"WebKitDebugScriptSourceProfilingEnabled"];
}

static auto prepareScriptSourceProfilingTest(bool preference)
{
    setAlwaysProfileScriptSources(true);
    setScriptSourceProfilingDefault(preference);
    return makeScopeExit([] {
        removeScriptSourceProfilingDefault();
        setAlwaysProfileScriptSources(false);
    });
}

static RetainPtr<WKWebsiteDataStore> scriptProfilingDataStore(const TestWebKitAPI::HTTPServer& server, bool isPersistent)
{
    RetainPtr storeConfiguration = isPersistent ? adoptNS([[_WKWebsiteDataStoreConfiguration alloc] init]) : adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    return adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
}

enum class ScriptSourceProfilingPreference : uint8_t { Default, On, Off };

static RetainPtr<TestWKWebView> scriptProfilingWebView(WKWebsiteDataStore *dataStore, RetainPtr<TestNavigationDelegate>& delegate, ScriptSourceProfilingPreference preference = ScriptSourceProfilingPreference::Default, WKProcessPool *processPool = nil)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setWebsiteDataStore:dataStore];
    [configuration _setAllowTestOnlyIPC:YES];
    if (processPool)
        [configuration setProcessPool:processPool];
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"IPCTestingAPIEnabled"])
            [[configuration preferences] _setEnabled:YES forFeature:feature];
        if ([feature.key isEqualToString:@"IgnoreInvalidMessageWhenIPCTestingAPIEnabled"])
            [[configuration preferences] _setEnabled:NO forFeature:feature];
        if ([feature.key isEqualToString:@"ScriptSourceProfilingEnabled"] && preference != ScriptSourceProfilingPreference::Default)
            [[configuration preferences] _setEnabled:preference == ScriptSourceProfilingPreference::On forFeature:feature];
    }

    NSURL *coreIPCURL = [NSBundle.test_resourcesBundle URLForResource:@"coreipc" withExtension:@"js"];
    RetainPtr coreIPCSource = adoptNS([[NSString alloc] initWithContentsOfURL:coreIPCURL encoding:NSUTF8StringEncoding error:nil]);
    RetainPtr helperSource = [NSString stringWithFormat:@"%@\n%@", coreIPCSource.get(), String { scriptProfilingIPCScript }.createNSString().get()];
    RetainPtr helper = adoptNS([[WKUserScript alloc] initWithSource:helperSource.get() injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]);
    [[configuration userContentController] addUserScript:helper.get()];

    delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    [webView setNavigationDelegate:delegate.get()];
    return webView;
}

static RetainPtr<NSArray> profiledRecordsSinceLastCall(TestWKWebView *webView)
{
    NSError *error = nil;
    id result = [webView objectByCallingAsyncFunction:@"return await fetchProfiledRecords();" withArguments:nil error:&error];
    if (error) {
        ADD_FAILURE() << "fetching the profiled scripts failed: " << error.description.UTF8String;
        return @[ ];
    }
    RetainPtr string = dynamic_objc_cast<NSString>(result);
    if (!string) {
        ADD_FAILURE() << "the profiled scripts were not a string";
        return @[ ];
    }
    id records = [NSJSONSerialization JSONObjectWithData:[string dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
    if (RetainPtr array = dynamic_objc_cast<NSArray>(records))
        return array;
    ADD_FAILURE() << "the profiled scripts were not a JSON array: " << [[string substringToIndex:std::min<NSUInteger>([string length], 8000)] UTF8String];
    return @[ ];
}

static NSDictionary *findRecord(NSArray *records, NSString *sourceMarker)
{
    for (NSDictionary *record in records) {
        if ([record[@"source"] containsString:sourceMarker])
            return record;
    }
    return nil;
}

static bool hasRecord(NSArray *records, NSString *sourceMarker)
{
    return !!findRecord(records, sourceMarker);
}

static void waitForPageScripts(TestWKWebView *webView)
{
    [webView objectByCallingAsyncFunction:@"await (window.pageScriptsDidRun ?? Promise.resolve()); return true;" withArguments:nil];
}

static RetainPtr<NSArray> flushedRecords(TestWKWebView *webView)
{
    __block bool flushed = false;
    [webView _flushScriptSourceProfilerForTesting:^{
        flushed = true;
    }];
    TestWebKitAPI::Util::run(&flushed);
    return profiledRecordsSinceLastCall(webView);
}

static void loadAndWait(TestWKWebView *webView, dispatch_block_t startLoad)
{
    RetainPtr delegate = dynamic_objc_cast<TestNavigationDelegate>([webView navigationDelegate]);
    __block bool finished = false;
    __block RetainPtr<NSString> failure;
    [delegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        finished = true;
    }];
    [delegate setDidFailProvisionalNavigation:^(WKWebView *, WKNavigation *, NSError *error) {
        failure = error.description;
        finished = true;
    }];
    [delegate setDidFailNavigation:^(WKWebView *, WKNavigation *, NSError *error) {
        failure = error.description;
        finished = true;
    }];
    startLoad();
    auto deadline = MonotonicTime::now() + 10_s;
    while (!finished && MonotonicTime::now() < deadline)
        TestWebKitAPI::Util::spinRunLoop(1);
    [delegate setDidFinishNavigation:nil];
    [delegate setDidFailProvisionalNavigation:nil];
    [delegate setDidFailNavigation:nil];
    if (failure)
        ADD_FAILURE() << "the load failed: " << [failure UTF8String];
    else if (!finished)
        ADD_FAILURE() << "timed out loading";
}

static constexpr int maximumScriptProfilingLoads = 4;

static NSURL *scriptProfilingURL(NSString *path, int load)
{
    return [NSURL URLWithString:[NSString stringWithFormat:@"https://alpha-test.com%@%@n=%d", path, [path containsString:@"?"] ? @"&" : @"?", load]];
}

static TestWebKitAPI::HTTPServer scriptProfilingServer()
{
    auto javaScript = [](String&& body) -> TestWebKitAPI::HTTPResponse {
        return { { { "Content-Type"_s, "text/javascript"_s } }, WTF::move(body) };
    };
    auto html = [](String&& body) -> TestWebKitAPI::HTTPResponse {
        return { { { "Content-Type"_s, "text/html"_s } }, WTF::move(body) };
    };
    TestWebKitAPI::HTTPServer::ResponseMap responses;
    responses.add("/external.js"_s, javaScript("var EXTERNAL_MARKER = 1;"_s));
    responses.add("/module.mjs"_s, javaScript("export const MODULE_MARKER = 1;"_s));
    responses.add("/worker.js"_s, javaScript("var WORKER_MARKER = 1; postMessage('ran');"_s));
    responses.add("/frame"_s, html("<script>var SANDBOXED_FRAME_MARKER = 1;</script>"_s));
    for (int load = 0; load < maximumScriptProfilingLoads; ++load) {
        responses.add(makeString("/?n="_s, load), html(
            "<script>var INLINE_MARKER = 1;</script>"
            "<script src=\"/external.js\"></script>"
            "<script type=\"module\" src=\"/module.mjs\"></script>"
            "<script>eval(\"var EVAL_MARKER = 1;\"); new Function(\"return 'FUNCTION_MARKER';\");"
            "const worker = new Worker('/worker.js'); window.pageScriptsDidRun = new Promise(resolve => { worker.onmessage = resolve; });</script>"_s));
        responses.add(makeString("/sandboxed?n="_s, load), html(
            "<iframe sandbox=\"allow-scripts\" src=\"https://beta-test.com/frame\"></iframe>"
            "<iframe sandbox=\"allow-scripts\" srcdoc=\"<script>var SRCDOC_MARKER = 1;</script>\"></iframe>"_s));
    }
    return TestWebKitAPI::HTTPServer(WTF::move(responses), TestWebKitAPI::HTTPServer::Protocol::HttpsProxy);
}

// Records for testing are collected only from the first time they are fetched. So this
// first load only starts this, then the second load returns the records.
static RetainPtr<NSArray> loadPathAndCollect(TestWKWebView *webView, NSString *path)
{
    auto load = [&](int loadIndex) {
        loadAndWait(webView, ^{
            [webView loadRequest:[NSURLRequest requestWithURL:scriptProfilingURL(path, loadIndex)]];
        });
        waitForPageScripts(webView);
    };
    load(0);
    flushedRecords(webView);
    load(1);
    return flushedRecords(webView);
}

static void expectScriptsAreProfiled(const TestWebKitAPI::HTTPServer& server)
{
    setScriptSourceProfilingDefault(true);
    RetainPtr<TestNavigationDelegate> delegate;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] init]);
    RetainPtr webView = scriptProfilingWebView(scriptProfilingDataStore(server, true).get(), delegate, ScriptSourceProfilingPreference::Default, processPool.get());
    auto records = loadPathAndCollect(webView.get(), @"/");
    EXPECT_TRUE(hasRecord(records.get(), @"INLINE_MARKER")) << "positive control: nothing was profiled";
    EXPECT_TRUE(hasRecord(records.get(), @"EXTERNAL_MARKER")) << "positive control: a loaded script was not profiled";
}

TEST(NetworkProcess, ScriptSourceProfilingScriptKinds)
{
    auto cleanup = prepareScriptSourceProfilingTest(true);

    auto server = scriptProfilingServer();
    RetainPtr<TestNavigationDelegate> delegate;
    RetainPtr webView = scriptProfilingWebView(scriptProfilingDataStore(server, true).get(), delegate);

    auto records = loadPathAndCollect(webView.get(), @"/");

    EXPECT_TRUE(hasRecord(records.get(), @"INLINE_MARKER"));
    EXPECT_TRUE(hasRecord(records.get(), @"EXTERNAL_MARKER"));
    EXPECT_TRUE(hasRecord(records.get(), @"MODULE_MARKER"));
    EXPECT_TRUE(hasRecord(records.get(), @"WORKER_MARKER"));

    bool sawEval = false;
    bool sawFunction = false;
    for (NSDictionary *record in records.get()) {
        if ([record[@"source"] containsString:@"EVAL_MARKER"] && [record[@"type"] intValue] == SourceTypeEval)
            sawEval = true;
        if ([record[@"source"] containsString:@"FUNCTION_MARKER"] && [record[@"type"] intValue] == SourceTypeFunction)
            sawFunction = true;
    }
    EXPECT_TRUE(sawEval);
    EXPECT_TRUE(sawFunction);
}

TEST(NetworkProcess, ScriptSourceProfilingExcludesEphemeralSessions)
{
    auto cleanup = prepareScriptSourceProfilingTest(true);

    auto server = scriptProfilingServer();
    RetainPtr<TestNavigationDelegate> delegate;
    RetainPtr webView = scriptProfilingWebView(scriptProfilingDataStore(server, false).get(), delegate);

    auto records = loadPathAndCollect(webView.get(), @"/");
    EXPECT_FALSE(hasRecord(records.get(), @"INLINE_MARKER"));
    EXPECT_FALSE(hasRecord(records.get(), @"EXTERNAL_MARKER"));

    expectScriptsAreProfiled(server);
}

TEST(NetworkProcess, ScriptSourceProfilingNotInstalledWhenThePreferenceIsOffAtLaunch)
{
    auto cleanup = prepareScriptSourceProfilingTest(false);

    auto server = scriptProfilingServer();
    RetainPtr<TestNavigationDelegate> delegate;
    RetainPtr webView = scriptProfilingWebView(scriptProfilingDataStore(server, true).get(), delegate, ScriptSourceProfilingPreference::On);
    __block bool didTerminate = false;
    [delegate setWebContentProcessDidTerminate:^(WKWebView *, _WKProcessTerminationReason) {
        didTerminate = true;
    }];

    auto records = loadPathAndCollect(webView.get(), @"/");
    EXPECT_FALSE(hasRecord(records.get(), @"INLINE_MARKER"));
    EXPECT_FALSE(didTerminate);

    expectScriptsAreProfiled(server);
}

TEST(NetworkProcess, ScriptSourceProfilingDropsReportsOfAPageWithThePreferenceOffAndDoesNotTerminateTheWebProcess)
{
    auto cleanup = prepareScriptSourceProfilingTest(true);

    auto server = scriptProfilingServer();
    RetainPtr<TestNavigationDelegate> delegate;
    RetainPtr webView = scriptProfilingWebView(scriptProfilingDataStore(server, true).get(), delegate, ScriptSourceProfilingPreference::Off);
    __block bool didTerminate = false;
    [delegate setWebContentProcessDidTerminate:^(WKWebView *, _WKProcessTerminationReason) {
        didTerminate = true;
    }];

    auto records = loadPathAndCollect(webView.get(), @"/");
    pid_t processIdentifier = [webView _webProcessIdentifier];
    [webView objectByEvaluatingJavaScript:@"for (let i = 0; i < 50; ++i) eval('var AFTER_OFF_' + i + ' = 1;');"];
    loadAndWait(webView.get(), ^{
        [webView loadRequest:[NSURLRequest requestWithURL:scriptProfilingURL(@"/", 2)]];
    });
    waitForPageScripts(webView.get());
    auto afterwards = flushedRecords(webView.get());

    EXPECT_FALSE(hasRecord(records.get(), @"INLINE_MARKER"));
    EXPECT_FALSE(hasRecord(afterwards.get(), @"AFTER_OFF_"));
    EXPECT_FALSE(hasRecord(afterwards.get(), @"INLINE_MARKER"));
    EXPECT_FALSE(didTerminate);
    EXPECT_EQ(processIdentifier, [webView _webProcessIdentifier]);
    EXPECT_EQ(2, [[webView objectByEvaluatingJavaScript:@"1 + 1"] intValue]);

    expectScriptsAreProfiled(server);
}

TEST(NetworkProcess, ScriptSourceProfilingTerminatesAnEphemeralWebProcessThatReportsScripts)
{
    auto cleanup = prepareScriptSourceProfilingTest(true);

    auto server = scriptProfilingServer();
    RetainPtr<TestNavigationDelegate> delegate;
    RetainPtr webView = scriptProfilingWebView(scriptProfilingDataStore(server, false).get(), delegate, ScriptSourceProfilingPreference::On);
    __block bool didTerminate = false;
    [delegate setWebContentProcessDidTerminate:^(WKWebView *, _WKProcessTerminationReason) {
        didTerminate = true;
    }];

    loadAndWait(webView.get(), ^{
        [webView loadRequest:[NSURLRequest requestWithURL:scriptProfilingURL(@"/", 0)]];
    });
    [webView evaluateJavaScript:@"reportForgedScript()" completionHandler:nil];
    TestWebKitAPI::Util::run(&didTerminate);
    EXPECT_TRUE(didTerminate);

    expectScriptsAreProfiled(server);
}

TEST(NetworkProcess, ScriptSourceProfilingURLs)
{
    auto cleanup = prepareScriptSourceProfilingTest(true);

    auto server = scriptProfilingServer();
    RetainPtr<TestNavigationDelegate> delegate;
    RetainPtr webView = scriptProfilingWebView(scriptProfilingDataStore(server, true).get(), delegate);

    auto records = loadPathAndCollect(webView.get(), @"/");
    NSDictionary *external = findRecord(records.get(), @"EXTERNAL_MARKER");
    EXPECT_WK_STREQ("https://alpha-test.com/external.js", external[@"sourceURL"]);
    EXPECT_TRUE([external[@"pageURL"] hasPrefix:@"https://alpha-test.com/?n=1"]);
    EXPECT_EQ(0u, [external[@"frameURL"] length]);
    NSDictionary *worker = findRecord(records.get(), @"WORKER_MARKER");
    EXPECT_WK_STREQ("https://alpha-test.com/worker.js", worker[@"sourceURL"]);
    EXPECT_EQ(0u, [worker[@"pageURL"] length]);

    records = loadPathAndCollect(webView.get(), @"/sandboxed");
    NSDictionary *frame = findRecord(records.get(), @"SANDBOXED_FRAME_MARKER");
    EXPECT_TRUE([frame[@"pageURL"] hasPrefix:@"https://alpha-test.com/sandboxed"]);
    EXPECT_WK_STREQ("https://beta-test.com/frame", frame[@"frameURL"]);
    EXPECT_WK_STREQ("about:srcdoc", findRecord(records.get(), @"SRCDOC_MARKER")[@"frameURL"]);
}

#endif // ENABLE(IPC_TESTING_API) && ENABLE(SCRIPT_SOURCE_PROFILING) && PLATFORM(COCOA)

TEST(NetworkProcess, Entitlements)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:adoptNS([[WKWebViewConfiguration alloc] init]).get()]);
    [webView synchronouslyLoadTestPageNamed:@"simple"];
    WKWebsiteDataStore *store = [webView configuration].websiteDataStore;
    bool hasEntitlement = [store _networkProcessHasEntitlementForTesting:@"com.apple.rootless.storage.WebKitNetworkingSandbox"];
#if PLATFORM(MAC) && USE(APPLE_INTERNAL_SDK)
    EXPECT_TRUE(hasEntitlement);
#else
    EXPECT_FALSE(hasEntitlement);
#endif
    EXPECT_FALSE([store _networkProcessHasEntitlementForTesting:@"test failure case"]);
}

TEST(WebKit, HTTPReferer)
{
    auto checkReferer = [] (NSURL *baseURL, const char* expectedReferer) {
        using namespace TestWebKitAPI;
        bool done = false;
        HTTPServer server([&](Connection connection) {
            connection.receiveHTTPRequest([connection, expectedReferer, &done] (Vector<char>&& request) {
                if (expectedReferer) {
                    auto expectedHeaderField = makeString("Referer: "_s, unsafeSpan(expectedReferer), "\r\n"_s);
                    EXPECT_TRUE(contains(request.span(), utf8Bytes(expectedHeaderField).span()));
                } else
                    EXPECT_FALSE(contains(request.span(), "Referer:"_span));
                done = true;
            });
        });
        RetainPtr webView = adoptNS([WKWebView new]);
        [webView loadHTMLString:[NSString stringWithFormat:@"<meta name='referrer' content='unsafe-url'><body onload='document.getElementById(\"formID\").submit()'><form id='formID' method='post' action='http://127.0.0.1:%d/'></form></body>", server.port()] baseURL:baseURL];
        Util::run(&done);
    };
    
    Vector<char> a5k(FillWith { }, 5000, 'a');
    a5k.append(0);
    Vector<char> a3k(FillWith { }, 3000, 'a');
    a3k.append(0);
    NSString *longPath = [NSString stringWithFormat:@"http://webkit.org/%s?asdf", a5k.span().data()];
    NSString *shorterPath = [NSString stringWithFormat:@"http://webkit.org/%s?asdf", a3k.span().data()];
    NSString *longHost = [NSString stringWithFormat:@"http://webkit.org%s/path", a5k.span().data()];
    NSString *shorterHost = [NSString stringWithFormat:@"http://webkit.org%s/path", a3k.span().data()];
    checkReferer([NSURL URLWithString:longPath], "http://webkit.org/");
    checkReferer([NSURL URLWithString:shorterPath], shorterPath.UTF8String);
    checkReferer([NSURL URLWithString:longHost], nullptr);
    checkReferer([NSURL URLWithString:shorterHost], shorterHost.UTF8String);
}

TEST(NetworkProcess, LaunchOnlyWhenNecessary)
{
    RetainPtr<WKWebsiteDataStore> websiteDataStore;

    @autoreleasepool {
        RetainPtr webView = adoptNS([WKWebView new]);
        websiteDataStore = [webView configuration].websiteDataStore;
        [websiteDataStore _setResourceLoadStatisticsEnabled:YES];
        [[webView configuration].processPool _registerURLSchemeAsSecure:@"test"];
        [[webView configuration].processPool _registerURLSchemeAsBypassingContentSecurityPolicy:@"test"];
    }

    TestWebKitAPI::Util::spinRunLoop(10);
    EXPECT_FALSE([websiteDataStore _networkProcessExists]);
}

TEST(NetworkProcess, CrashWhenNotAssociatedWithDataStore)
{
    pid_t networkProcessPID = 0;
    @autoreleasepool {
        RetainPtr viewConfiguration = adoptNS([[WKWebViewConfiguration alloc] init]);
        RetainPtr dataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
        RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);
        [viewConfiguration setWebsiteDataStore:dataStore.get()];
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:viewConfiguration.get()]);
        [webView loadHTMLString:@"foo" baseURL:[NSURL URLWithString:@"about:blank"]];
        while (![dataStore _networkProcessIdentifier])
            TestWebKitAPI::Util::spinRunLoop(10);
        networkProcessPID = [dataStore _networkProcessIdentifier];
        EXPECT_TRUE(!!networkProcessPID);
    }
    TestWebKitAPI::Util::spinRunLoop(10);

    // Kill the network process once it is no longer associated with any WebsiteDataStore.
    kill(networkProcessPID, 9);
    TestWebKitAPI::Util::spinRunLoop(10);

    RetainPtr viewConfiguration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr dataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:viewConfiguration.get()]);
    [webView synchronouslyLoadTestPageNamed:@"simple"];
    EXPECT_NE(networkProcessPID, [webView configuration].websiteDataStore._networkProcessIdentifier);
}

TEST(NetworkProcess, TerminateWhenNoWebsiteDataStore)
{
    pid_t networkProcessIdentifier = 0;
    @autoreleasepool {
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        auto nonPersistentStore = [WKWebsiteDataStore nonPersistentDataStore];
        configuration.get().websiteDataStore = nonPersistentStore;
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 0, 0) configuration:configuration.get()]);
        [webView synchronouslyLoadTestPageNamed:@"simple"];
        EXPECT_TRUE([WKWebsiteDataStore _defaultNetworkProcessExists]);

        networkProcessIdentifier = [nonPersistentStore _networkProcessIdentifier];
        EXPECT_NE(networkProcessIdentifier, 0);
    }

    while (!kill(networkProcessIdentifier, 0))
        TestWebKitAPI::Util::spinRunLoop();
    EXPECT_TRUE(errno == ESRCH);
    EXPECT_FALSE([WKWebsiteDataStore _defaultNetworkProcessExists]);
}

TEST(NetworkProcess, TerminateWhenNoDefaultWebsiteDataStore)
{
    pid_t networkProcessIdentifier = 0;
    @autoreleasepool {
        RetainPtr webView = adoptNS([WKWebView new]);
        [webView synchronouslyLoadTestPageNamed:@"simple"];
        EXPECT_TRUE([WKWebsiteDataStore _defaultNetworkProcessExists]);

        networkProcessIdentifier = [webView.get().configuration.websiteDataStore _networkProcessIdentifier];
        EXPECT_NE(networkProcessIdentifier, 0);
    }

    [WKWebsiteDataStore _deleteDefaultDataStoreForTesting];

    while (!kill(networkProcessIdentifier, 0))
        TestWebKitAPI::Util::spinRunLoop();
    EXPECT_TRUE(errno == ESRCH);
    EXPECT_FALSE([WKWebsiteDataStore _defaultNetworkProcessExists]);
}

TEST(NetworkProcess, FetchLaterSurvivesLastEphemeralWebViewClosing)
{
    using namespace TestWebKitAPI;

    bool receivedFetchLaterRequest { false };
    bool receivedRedirectedRequest { false };
    std::optional<Connection> fetchLaterConnection;
    Function<void(Connection)> receiveRequest;
    receiveRequest = [&](Connection connection) {
        connection.receiveHTTPRequest([&, connection](Vector<char>&& request) {
            auto path = HTTPServer::parsePath(request);
            if (path == "/"_s) {
                connection.send(HTTPResponse("main resource"_s).serialize(), [&, connection] {
                    receiveRequest(connection);
                });
                return;
            }
            if (path == "/fetch-later"_s) {
                EXPECT_TRUE(contains(request.span(), "POST /fetch-later HTTP/1.1\r\n"_span));
                EXPECT_TRUE(contains(request.span(), "body"_span));
                fetchLaterConnection = connection;
                receivedFetchLaterRequest = true;
                return;
            }
            if (path == "/redirected"_s) {
                receivedRedirectedRequest = true;
                connection.send(HTTPResponse("done"_s).serialize());
                return;
            }
            ASSERT_NOT_REACHED();
            return;
        });
    };
    HTTPServer server([&](Connection connection) {
        receiveRequest(connection);
    });

    @autoreleasepool {
        RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
        processPoolConfiguration.get().usesWebProcessCache = NO;
        processPoolConfiguration.get().prewarmsProcessesAutomatically = NO;
        RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        configuration.get().processPool = processPool.get();
        configuration.get().websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
        bool foundFetchLaterFeature { false };
        for (_WKFeature *feature in [WKPreferences _features]) {
            if ([feature.key isEqualToString:@"FetchLaterAPIEnabled"]) {
                [[configuration preferences] _setEnabled:YES forFeature:feature];
                foundFetchLaterFeature = true;
                break;
            }
        }
        ASSERT_TRUE(foundFetchLaterFeature);
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
        [webView synchronouslyLoadRequest:server.request()];
        EXPECT_WK_STREQ(@"false", [webView objectByEvaluatingJavaScript:@"fetchLater('/fetch-later', { method: 'POST', body: 'body' }).activated.toString()"]);
        [webView _close];
    }

    EXPECT_TRUE(Util::waitFor([&] {
        return receivedFetchLaterRequest;
    }));
    ASSERT_TRUE(fetchLaterConnection);

    auto connection = *fetchLaterConnection;
    connection.send("HTTP/1.1 302 Found\r\nLocation: /redirected\r\nContent-Length: 0\r\n\r\n"_s, [&, connection] {
        receiveRequest(connection);
    });
    EXPECT_TRUE(Util::waitFor([&] {
        return receivedRedirectedRequest;
    }));
}

#if PLATFORM(MAC) && USE(RUNNINGBOARD)

static bool isTaskSuspended(pid_t pid)
{
    mach_port_t task = MACH_PORT_NULL;
    if (task_name_for_pid(mach_task_self(), pid, &task) != KERN_SUCCESS)
        return false;

    auto scope = makeScopeExit([task]() {
        mach_port_deallocate(mach_task_self(), task);
    });

    mach_task_basic_info_data_t basicInfo;
    mach_msg_type_number_t basicInfoCount = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(task, MACH_TASK_BASIC_INFO, (task_info_t)&basicInfo, &basicInfoCount) != KERN_SUCCESS)
        return false;

    return basicInfo.suspend_count;
}

TEST(NetworkProcess, TerminateWhenNetworkProcessIsSuspended)
{
    pid_t networkProcessIdentifier = 0;
    @autoreleasepool {
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        auto nonPersistentStore = [WKWebsiteDataStore nonPersistentDataStore];

        bool networkProcessLaunched = TestWebKitAPI::Util::waitFor([&]() {
            networkProcessIdentifier = [nonPersistentStore _networkProcessIdentifier];
            return !!networkProcessIdentifier;
        });
        ASSERT_TRUE(networkProcessLaunched);

        [nonPersistentStore _forceNetworkProcessToTaskSuspendForTesting];

        bool isNetworkProcessTaskSuspended = TestWebKitAPI::Util::waitFor([&]() {
            return isTaskSuspended(networkProcessIdentifier);
        });
        ASSERT_TRUE(isNetworkProcessTaskSuspended);
    }

    bool networkProcessExited = TestWebKitAPI::Util::waitFor([&]() {
        return kill(networkProcessIdentifier, 0) == -1 && errno == ESRCH;
    });
    ASSERT_TRUE(networkProcessExited);
    ASSERT_FALSE([WKWebsiteDataStore _defaultNetworkProcessExists]);
}

#endif

TEST(NetworkProcess, DoNotLaunchOnDataStoreDestruction)
{
    RetainPtr storeConfiguration1 = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    RetainPtr websiteDataStore1 = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration: storeConfiguration1.get()]);

    EXPECT_FALSE([WKWebsiteDataStore _defaultNetworkProcessExists]);
    @autoreleasepool {
        RetainPtr storeConfiguration2 = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
        RetainPtr websiteDataStore2 = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration: storeConfiguration2.get()]);
    }

    TestWebKitAPI::Util::spinRunLoop(10);
    EXPECT_FALSE([WKWebsiteDataStore _defaultNetworkProcessExists]);
}

TEST(NetworkProcess, CORSPreflightCachePartitioned)
{
    using namespace TestWebKitAPI;
    size_t preflightRequestsReceived { 0 };
    HTTPServer server([&] (Connection connection) {
        connection.receiveHTTPRequest([&, connection] (Vector<char>&& request) {
            EXPECT_TRUE(spanHasPrefix(request.span(), "OPTIONS / HTTP/1.1\r\n"_span));
            EXPECT_TRUE(contains(request.span(), "Origin: http://example.com\r\n"_span));
            EXPECT_TRUE(contains(request.span(), "Access-Control-Request-Method: DELETE\r\n"_span));
            
            constexpr auto response =
            "HTTP/1.1 204 No Content\r\n"
            "Access-Control-Allow-Origin: http://example.com\r\n"
            "Access-Control-Allow-Methods: OPTIONS, GET, POST, DELETE\r\n"
            "Cache-Control: max-age=604800\r\n\r\n"_s;
            connection.send(response, [&, connection] {
                connection.receiveHTTPRequest([&, connection] (Vector<char>&& request) {
                    EXPECT_TRUE(spanHasPrefix(request.span(), "DELETE / HTTP/1.1\r\n"_span));
                    EXPECT_TRUE(contains(request.span(), "Origin: http://example.com\r\n"_span));
                    constexpr auto response =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 2\r\n\r\n"
                    "hi"_s;
                    connection.send(response, [&, connection] {
                        preflightRequestsReceived++;
                    });
                });
            });
        });
    });
    NSString *html = [NSString stringWithFormat:@"<script>var xhr = new XMLHttpRequest();xhr.open('DELETE', 'http://localhost:%d/');xhr.send()</script>", server.port()];
    NSURL *baseURL = [NSURL URLWithString:@"http://example.com/"];
    RetainPtr firstWebView = adoptNS([WKWebView new]);
    [firstWebView loadHTMLString:html baseURL:baseURL];
    while (preflightRequestsReceived != 1)
        TestWebKitAPI::Util::spinRunLoop();

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    configuration.get().websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    RetainPtr secondWebView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [secondWebView loadHTMLString:html baseURL:baseURL];
    while (preflightRequestsReceived != 2)
        TestWebKitAPI::Util::spinRunLoop();
}

TEST(NetworkProcess, DistinctStoredCredentialsPolicyPartitionsConnections)
{
    using namespace TestWebKitAPI;
    HTTPServer server({
        { "/prime"_s, HTTPResponse({ { "Access-Control-Allow-Origin"_s, "*"_s } }, "prime"_s) },
        { "/api"_s, HTTPResponse({ { "Access-Control-Allow-Origin"_s, "*"_s } }, "api"_s) },
    });

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView synchronouslyLoadHTMLString:@"<body>" baseURL:[NSURL URLWithString:@"http://example.com/"]];

    RetainPtr origin = server.origin().createNSString();
    RetainPtr script = [NSString stringWithFormat:
        @"await fetch('%@/prime', { mode: 'no-cors', credentials: 'include' });"
        "const response = await fetch('%@/api', { mode: 'cors', credentials: 'omit' });"
        "return await response.text();", origin.get(), origin.get()];

    EXPECT_WK_STREQ("api", [webView objectByCallingAsyncFunction:script.get() withArguments:@{ }]);
    EXPECT_EQ(server.totalRequests(), 2u);
    EXPECT_EQ(server.totalConnections(), 2u);
}

TEST(NetworkProcess, SameStoredCredentialsPolicyReusesConnections)
{
    using namespace TestWebKitAPI;
    HTTPServer server({
        { "/one"_s, HTTPResponse({ { "Access-Control-Allow-Origin"_s, "*"_s } }, "one"_s) },
        { "/two"_s, HTTPResponse({ { "Access-Control-Allow-Origin"_s, "*"_s } }, "two"_s) },
    });

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView synchronouslyLoadHTMLString:@"<body>" baseURL:[NSURL URLWithString:@"http://example.com/"]];

    RetainPtr origin = server.origin().createNSString();
    RetainPtr script = [NSString stringWithFormat:
        @"await fetch('%@/one', { mode: 'cors', credentials: 'omit' });"
        "const response = await fetch('%@/two', { mode: 'cors', credentials: 'omit' });"
        "return await response.text();", origin.get(), origin.get()];

    EXPECT_WK_STREQ("two", [webView objectByCallingAsyncFunction:script.get() withArguments:@{ }]);
    EXPECT_EQ(server.totalRequests(), 2u);
    EXPECT_EQ(server.totalConnections(), 1u);
}

static Vector<RetainPtr<WKScriptMessage>> networkProcessReceivedMessagesVector;
static bool networkProcessReceivedMessage = false;
static RetainPtr<WKScriptMessage> waitAndGetNextMessage()
{
    if (networkProcessReceivedMessagesVector.isEmpty()) {
        networkProcessReceivedMessage = false;
        TestWebKitAPI::Util::run(&networkProcessReceivedMessage);
    }

    EXPECT_EQ(networkProcessReceivedMessagesVector.size(), 1U);
    return networkProcessReceivedMessagesVector.takeLast();
}

@interface NetworkProcessTestMessageHandler : NSObject <WKScriptMessageHandler>
@end

@implementation NetworkProcessTestMessageHandler
- (void)userContentController:(WKUserContentController *)userContentController didReceiveScriptMessage:(WKScriptMessage *)message
{
    networkProcessReceivedMessagesVector.append(message);
    networkProcessReceivedMessage = true;
}
@end

static void waitUntilNetworkProcessIsResponsive(WKWebView *webView1, WKWebView *webView2)
{
    // We've just terminated and relaunched the network process. However, there is no easy well to tell if the webviews'
    // WebProcesses have been notified of the network process crash or not (we only know that the UIProcess was). Because
    // we don't want the test to go on with the WebProcesses using stale NetworkProcessConnections, we use the following
    // trick to wait until both WebProcesses are able to communicate with the new NetworkProcess:
    // The first WebProcess tries setting a cookie until the second Webview is able to see it.
    auto expectedCookieString = makeString("TEST="_s, createVersion4UUIDString());
    auto setTestCookieString = makeString("setInterval(() => { document.cookie='"_s, expectedCookieString, "'; }, 100);"_s);
    [webView1 evaluateJavaScript:setTestCookieString.createNSString().get() completionHandler: [&] (id result, NSError *error) {
        EXPECT_TRUE(!error);
    }];

    bool canSecondWebViewSeeNewCookie = false;
    do {
        TestWebKitAPI::Util::spinRunLoop(10);
        String cookieString = (NSString *)[webView2 objectByEvaluatingJavaScript:@"document.cookie"];
        canSecondWebViewSeeNewCookie = cookieString.contains(expectedCookieString);
    } while (!canSecondWebViewSeeNewCookie);
}

TEST(NetworkProcess, BroadcastChannelCrashRecovery)
{
    RetainPtr webViewConfiguration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr messageHandler = adoptNS([[NetworkProcessTestMessageHandler alloc] init]);
    [[webViewConfiguration userContentController] addScriptMessageHandler:messageHandler.get() name:@"test"];

    RetainPtr webView1 = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr webView2 = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);

    networkProcessReceivedMessage = false;
    networkProcessReceivedMessagesVector.clear();

    NSString *html = [NSString stringWithFormat:@"<script>let bc = new BroadcastChannel('test'); bc.onmessage = (msg) => { webkit.messageHandlers.test.postMessage(msg.data); };</script>"];
    NSURL *baseURL = [NSURL URLWithString:@"http://example.com/"];

    [webView1 synchronouslyLoadHTMLString:html baseURL:baseURL];
    [webView2 synchronouslyLoadHTMLString:html baseURL:baseURL];

    auto webPID1 = [webView1 _webProcessIdentifier];
    auto webPID2 = [webView2 _webProcessIdentifier];
    EXPECT_NE(webPID1, 0);
    EXPECT_NE(webPID2, 0);
    EXPECT_NE(webPID1, webPID2);

    auto networkPID = [[WKWebsiteDataStore defaultDataStore] _networkProcessIdentifier];
    EXPECT_NE(networkPID, 0);

    EXPECT_FALSE(networkProcessReceivedMessage);
    EXPECT_TRUE(networkProcessReceivedMessagesVector.isEmpty());

    // Test that initial communication from webView1 to webView2 works.
    networkProcessReceivedMessage = false;
    networkProcessReceivedMessagesVector.clear();
    bool finishedRunningScript = false;
    [webView1 evaluateJavaScript:@"bc.postMessage('foo')" completionHandler: [&] (id result, NSError *error) {
        EXPECT_TRUE(!error);
        finishedRunningScript = true;
    }];
    TestWebKitAPI::Util::run(&finishedRunningScript);

    TestWebKitAPI::Util::run(&networkProcessReceivedMessage);
    TestWebKitAPI::Util::spinRunLoop(10);

    EXPECT_EQ(networkProcessReceivedMessagesVector.size(), 1U);
    EXPECT_EQ([networkProcessReceivedMessagesVector[0] webView], webView2);
    EXPECT_WK_STREQ([networkProcessReceivedMessagesVector[0] body], @"foo");

    // Test that initial communication from webView2 to webView1 works.
    networkProcessReceivedMessage = false;
    networkProcessReceivedMessagesVector.clear();
    finishedRunningScript = false;
    [webView2 evaluateJavaScript:@"bc.postMessage('bar')" completionHandler: [&] (id result, NSError *error) {
        EXPECT_TRUE(!error);
        finishedRunningScript = true;
    }];
    TestWebKitAPI::Util::run(&finishedRunningScript);

    TestWebKitAPI::Util::run(&networkProcessReceivedMessage);
    TestWebKitAPI::Util::spinRunLoop(10);

    EXPECT_EQ(networkProcessReceivedMessagesVector.size(), 1U);
    EXPECT_EQ([networkProcessReceivedMessagesVector[0] webView], webView1);
    EXPECT_WK_STREQ([networkProcessReceivedMessagesVector[0] body], @"bar");

    // Kill the network process.
    kill(networkPID, 9);
    while ([[WKWebsiteDataStore defaultDataStore] _networkProcessIdentifier] == networkPID)
        TestWebKitAPI::Util::spinRunLoop(10);

    waitUntilNetworkProcessIsResponsive(webView1.get(), webView2.get());

    // Test that initial communication from webView1 to webView2 works.
    networkProcessReceivedMessage = false;
    networkProcessReceivedMessagesVector.clear();
    finishedRunningScript = false;
    [webView1 evaluateJavaScript:@"bc.postMessage('foo2')" completionHandler: [&] (id result, NSError *error) {
        EXPECT_TRUE(!error);
        finishedRunningScript = true;
    }];
    TestWebKitAPI::Util::run(&finishedRunningScript);

    TestWebKitAPI::Util::run(&networkProcessReceivedMessage);
    TestWebKitAPI::Util::spinRunLoop(10);

    EXPECT_EQ(networkProcessReceivedMessagesVector.size(), 1U);
    EXPECT_EQ([networkProcessReceivedMessagesVector[0] webView], webView2);
    EXPECT_WK_STREQ([networkProcessReceivedMessagesVector[0] body], @"foo2");

    // Test that initial communication from webView2 to webView1 works.
    networkProcessReceivedMessage = false;
    networkProcessReceivedMessagesVector.clear();
    finishedRunningScript = false;
    [webView2 evaluateJavaScript:@"bc.postMessage('bar2')" completionHandler: [&] (id result, NSError *error) {
        EXPECT_TRUE(!error);
        finishedRunningScript = true;
    }];
    TestWebKitAPI::Util::run(&finishedRunningScript);

    TestWebKitAPI::Util::run(&networkProcessReceivedMessage);
    TestWebKitAPI::Util::spinRunLoop(10);

    EXPECT_EQ(networkProcessReceivedMessagesVector.size(), 1U);
    EXPECT_EQ([networkProcessReceivedMessagesVector[0] webView], webView1);
    EXPECT_WK_STREQ([networkProcessReceivedMessagesVector[0] body], @"bar2");

    auto networkPID2 = [[WKWebsiteDataStore defaultDataStore] _networkProcessIdentifier];
    EXPECT_NE(networkPID2, 0);
    EXPECT_NE(networkPID, networkPID2);

    EXPECT_EQ(webPID1, [webView1 _webProcessIdentifier]);
    EXPECT_EQ(webPID2, [webView2 _webProcessIdentifier]);
}

#if HAVE(NSURLSESSION_TASK_DELEGATE)

@interface TestDataTaskDelegate : NSObject<_WKDataTaskDelegate>

@property (nonatomic, copy) void(^didReceiveAuthenticationChallenge)(_WKDataTask *, NSURLAuthenticationChallenge *, void(^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *));
@property (nonatomic, copy) void(^willPerformHTTPRedirection)(_WKDataTask *, NSHTTPURLResponse *, NSURLRequest *, void(^)(_WKDataTaskRedirectPolicy));
@property (nonatomic, copy) void (^didReceiveResponse)(_WKDataTask *, NSURLResponse *, void (^)(_WKDataTaskResponsePolicy));
@property (nonatomic, copy) void (^didReceiveData)(_WKDataTask *, NSData *);
@property (nonatomic, copy) void (^didCompleteWithError)(_WKDataTask *, NSError *);

@end

@implementation TestDataTaskDelegate

- (void)dataTask:(_WKDataTask *)dataTask didReceiveAuthenticationChallenge:(NSURLAuthenticationChallenge *)challenge completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))completionHandler
{
    if (_didReceiveAuthenticationChallenge)
        _didReceiveAuthenticationChallenge(dataTask, challenge, completionHandler);
    else
        completionHandler(NSURLSessionAuthChallengeRejectProtectionSpace, nil);
}

- (void)dataTask:(_WKDataTask *)dataTask willPerformHTTPRedirection:(NSHTTPURLResponse *)response newRequest:(NSURLRequest *)request decisionHandler:(void (^)(_WKDataTaskRedirectPolicy))decisionHandler
{
    if (_willPerformHTTPRedirection)
        _willPerformHTTPRedirection(dataTask, response, request, decisionHandler);
    else
        decisionHandler(_WKDataTaskRedirectPolicyAllow);
}

- (void)dataTask:(_WKDataTask *)dataTask didReceiveResponse:(NSURLResponse *)response decisionHandler:(void (^)(_WKDataTaskResponsePolicy))decisionHandler
{
    if (_didReceiveResponse)
        _didReceiveResponse(dataTask, response, decisionHandler);
    else
        decisionHandler(_WKDataTaskResponsePolicyAllow);
}

- (void)dataTask:(_WKDataTask *)dataTask didReceiveData:(NSData *)data
{
    if (_didReceiveData)
        _didReceiveData(dataTask, data);
}

- (void)dataTask:(_WKDataTask *)dataTask didCompleteWithError:(NSError *)error
{
    if (_didCompleteWithError)
        _didCompleteWithError(dataTask, error);
}

@end

TEST(_WKDataTask, Basic)
{
    using namespace TestWebKitAPI;
    constexpr auto html = "<script>document.cookie='testkey=value'</script>"_s;
    constexpr auto secondResponse = "second response"_s;
    Vector<char> secondRequest;
    auto server = HTTPServer(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/initial_request"_s) {
                co_await connection.awaitableSend(HTTPResponse(html).serialize());
                continue;
            }
            if (path == "/second_request"_s) {
                secondRequest = WTF::move(request);
                co_await connection.awaitableSend(HTTPResponse(secondResponse).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    });
    RetainPtr webView = adoptNS([TestWKWebView new]);
    [webView synchronouslyLoadRequest:server.request("/initial_request"_s)];

    __block bool done = false;
    RetainPtr<NSMutableURLRequest> postRequest = adoptNS([server.request("/second_request"_s) mutableCopy]);
    [postRequest setMainDocumentURL:postRequest.get().URL];
    [postRequest setHTTPMethod:@"POST"];
    auto requestBody = "request body";
    [postRequest setHTTPBody:[NSData dataWithBytes:requestBody length:strlen(requestBody)]];
    [webView _dataTaskWithRequest:postRequest.get() completionHandler:^(_WKDataTask *task) {
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        __block bool receivedResponse = false;
        delegate.get().didReceiveResponse = ^(_WKDataTask *, NSURLResponse *response, void (^decisionHandler)(_WKDataTaskResponsePolicy)) {
            EXPECT_WK_STREQ(response.URL.absoluteString, postRequest.get().URL.absoluteString);
            receivedResponse = true;
            decisionHandler(_WKDataTaskResponsePolicyAllow);
        };
        __block bool receivedData = false;
        delegate.get().didReceiveData = ^(_WKDataTask *, NSData *data) {
            EXPECT_TRUE(receivedResponse);
            EXPECT_EQ(data.length, strlen(secondResponse));
            EXPECT_TRUE(!memcmp(data.bytes, secondResponse, data.length));
            receivedData = true;
        };
        delegate.get().didCompleteWithError = ^(_WKDataTask *, NSError *error) {
            EXPECT_TRUE(receivedData);
            EXPECT_NULL(error);
            done = true;
        };
    }];
    Util::run(&done);
    EXPECT_TRUE(contains(secondRequest.span(), "Cookie: testkey=value\r\n"_span));
    EXPECT_WK_STREQ(HTTPServer::parseBody(secondRequest), requestBody);

    done = false;
    __block RetainPtr<_WKDataTask> retainedTask;
    [webView _dataTaskWithRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"unsupported:blank"]] completionHandler:^(_WKDataTask *task) {
        retainedTask = task;
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        __block bool receivedResponse = false;
        delegate.get().didReceiveResponse = ^(_WKDataTask *, NSURLResponse *response, void (^decisionHandler)(_WKDataTaskResponsePolicy)) {
            receivedResponse = true;
        };
        __block bool receivedData = false;
        delegate.get().didReceiveData = ^(_WKDataTask *, NSData *data) {
            receivedData = true;
        };
        delegate.get().didCompleteWithError = ^(_WKDataTask *task, NSError *error) {
            EXPECT_FALSE(receivedResponse);
            EXPECT_FALSE(receivedData);
            EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
            EXPECT_EQ(error.code, NSURLErrorUnsupportedURL);
            EXPECT_NOT_NULL(task.delegate);
            done = true;
        };
    }];
    Util::run(&done);
    EXPECT_NOT_NULL(retainedTask.get());
    EXPECT_NULL(retainedTask.get().delegate);

    done = false;
    [webView _dataTaskWithRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org<>/"]] completionHandler:^(_WKDataTask *task) {
        retainedTask = task;
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        delegate.get().didCompleteWithError = ^(_WKDataTask *task, NSError *error) {
            EXPECT_WK_STREQ(error.domain, WebKitErrorDomain);
            EXPECT_EQ(error.code, _WKErrorCodeCannotShowURL);
            done = true;
        };
    }];
    Util::run(&done);
}

TEST(_WKDataTask, Cookies)
{
    using namespace TestWebKitAPI;
    Vector<char> receivedRequest;
    HTTPServer server([&](Connection connection) {
        connection.receiveHTTPRequest([&, connection](Vector<char>&& request) {
            auto cookies = HTTPServer::parseCookies(request);
            receivedRequest = WTF::move(request);
            connection.send(HTTPResponse(cookies).serialize());
        });
    });

    RetainPtr dataStore = [WKWebsiteDataStore nonPersistentDataStore];
    RetainPtr cookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"testkey",
        NSHTTPCookieValue: @"testvalue",
        NSHTTPCookieDomain: @"127.0.0.1",
    }];
    __block bool setCookieDone = false;
    [dataStore.get().httpCookieStore setCookie:cookie.get() completionHandler:^{
        setCookieDone = true;
    }];
    Util::run(&setCookieDone);

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:dataStore.get()];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    __block bool done = false;
    __block RetainPtr<NSMutableData> receivedData = adoptNS([NSMutableData new]);
    [webView _dataTaskWithRequest:server.request() completionHandler:^(_WKDataTask *task) {
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        delegate.get().didReceiveData = ^(_WKDataTask *, NSData *data) {
            [receivedData appendData:data];
        };
        delegate.get().didCompleteWithError = ^(_WKDataTask *, NSError *error) {
            EXPECT_NULL(error);
            done = true;
        };
    }];
    Util::run(&done);

    RetainPtr echoedCookies = adoptNS([[NSString alloc] initWithData:receivedData.get() encoding:NSUTF8StringEncoding]);
    EXPECT_WK_STREQ(echoedCookies.get(), "testkey=testvalue");
    EXPECT_TRUE(contains(receivedRequest.span(), "Cookie: testkey=testvalue\r\n"_span));
}

TEST(NetworkProcess, CookiesSentFromFileURLWithUniversalAccess)
{
    auto runTest = [](bool testApplicationWithNewSDK) {
        using namespace TestWebKitAPI;
        Vector<char> receivedRequest;
        HTTPServer server([&](Connection connection) {
            connection.receiveHTTPRequest([&, connection](Vector<char>&& request) {
                auto cookies = HTTPServer::parseCookies(request);
                receivedRequest = WTF::move(request);
                connection.send(HTTPResponse(cookies).serialize());
            });
        });

        RetainPtr dataStore = [WKWebsiteDataStore nonPersistentDataStore];
        RetainPtr cookie = [NSHTTPCookie cookieWithProperties:@{
            NSHTTPCookiePath: @"/",
            NSHTTPCookieName: @"testkey",
            NSHTTPCookieValue: @"testvalue",
            NSHTTPCookieDomain: @"127.0.0.1",
        }];
        __block bool setCookieDone = false;
        [dataStore.get().httpCookieStore setCookie:cookie.get() completionHandler:^{
            setCookieDone = true;
        }];
        Util::run(&setCookieDone);

        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        [configuration setWebsiteDataStore:dataStore.get()];
        [configuration _setAllowUniversalAccessFromFileURLs:YES];
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

        NSURL *fileURL = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
        [webView loadFileURL:fileURL allowingReadAccessToURL:fileURL.URLByDeletingLastPathComponent];
        [webView _test_waitForDidFinishNavigation];
        EXPECT_TRUE([[webView URL] isFileURL]);

        NSError *error = nil;
        RetainPtr echoedCookies = dynamic_objc_cast<NSString>([webView objectByCallingAsyncFunction:@"const response = await fetch(url); return await response.text();" withArguments:@{ @"url": server.request().URL.absoluteString } error:&error]);
        EXPECT_NULL(error);

        if (testApplicationWithNewSDK) {
            EXPECT_WK_STREQ(echoedCookies.get(), "");
            EXPECT_FALSE(contains(receivedRequest.span(), "Cookie: testkey=testvalue\r\n"_span));
        } else {
            EXPECT_WK_STREQ(echoedCookies.get(), "testkey=testvalue");
            EXPECT_TRUE(contains(receivedRequest.span(), "Cookie: testkey=testvalue\r\n"_span));
        }

        // SDK-aligned behaviors are sent to the network process at launch, so it must be relaunched to pick up the change.
        [dataStore _terminateNetworkProcess];
    };

    WTF::enableAllSDKAlignedBehaviors();
    runTest(true);
    WTF::disableAllSDKAlignedBehaviors();
    runTest(false);
}

TEST(NetworkProcess, CookiesSentFromURLSchemeHandlerPage)
{
    using namespace TestWebKitAPI;
    Vector<char> receivedRequest;
    HTTPServer server([&](Connection connection) {
        connection.receiveHTTPRequest([&, connection](Vector<char>&& request) {
            auto cookies = HTTPServer::parseCookies(request);
            receivedRequest = WTF::move(request);
            connection.send(HTTPResponse({ { "Access-Control-Allow-Origin"_s, "app://localhost"_s }, { "Access-Control-Allow-Credentials"_s, "true"_s } }, cookies).serialize());
        });
    });

    RetainPtr dataStore = [WKWebsiteDataStore nonPersistentDataStore];
    RetainPtr cookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookiePath: @"/",
        NSHTTPCookieName: @"testkey",
        NSHTTPCookieValue: @"testvalue",
        NSHTTPCookieDomain: @"127.0.0.1",
    }];
    __block bool setCookieDone = false;
    [dataStore.get().httpCookieStore setCookie:cookie.get() completionHandler:^{
        setCookieDone = true;
    }];
    Util::run(&setCookieDone);

    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    [handler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
        respond(task, "<html></html>");
    }];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:dataStore.get()];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"app"];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"app://localhost/index.html"]]];
    EXPECT_WK_STREQ([[webView URL] absoluteString], "app://localhost/index.html");

    NSError *error = nil;
    RetainPtr echoedCookies = dynamic_objc_cast<NSString>([webView objectByCallingAsyncFunction:@"const response = await fetch(url, { credentials: 'include' }); return await response.text();" withArguments:@{ @"url": server.request().URL.absoluteString } error:&error]);
    EXPECT_NULL(error);

    EXPECT_WK_STREQ(echoedCookies.get(), "testkey=testvalue");
    EXPECT_TRUE(contains(receivedRequest.span(), "Cookie: testkey=testvalue\r\n"_span));
}

TEST(_WKDataTask, Challenge)
{
    using namespace TestWebKitAPI;
    HTTPServer server(HTTPServer::respondWithChallengeThenOK, HTTPServer::Protocol::Https);
    RetainPtr webView = adoptNS([TestWKWebView new]);

    __block bool done = false;
    [webView _dataTaskWithRequest:server.request() completionHandler:^(_WKDataTask *task) {
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        __block bool receivedServerTrustChallenge = false;
        __block bool receivedBasicAuthChallenge = false;
        delegate.get().didReceiveAuthenticationChallenge = ^(_WKDataTask *, NSURLAuthenticationChallenge *challenge, void (^completionHandler)(NSURLSessionAuthChallengeDisposition, NSURLCredential *)) {
            if ([challenge.protectionSpace.authenticationMethod isEqualToString:NSURLAuthenticationMethodServerTrust]) {
                EXPECT_FALSE(receivedBasicAuthChallenge);
                EXPECT_FALSE(receivedServerTrustChallenge);
                receivedServerTrustChallenge = true;
                completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
                return;
            }
            EXPECT_WK_STREQ(challenge.protectionSpace.authenticationMethod, NSURLAuthenticationMethodHTTPBasic);
            EXPECT_FALSE(receivedBasicAuthChallenge);
            EXPECT_TRUE(receivedServerTrustChallenge);
            receivedBasicAuthChallenge = true;
            completionHandler(NSURLSessionAuthChallengeUseCredential, nil);
        };
        __block bool receivedData = false;
        delegate.get().didReceiveData = ^(_WKDataTask *, NSData *data) {
            const char* expectedResponse = "<script>alert('success!')</script>";
            EXPECT_EQ(data.length, strlen(expectedResponse));
            EXPECT_TRUE(!memcmp(data.bytes, expectedResponse, data.length));
            receivedData = true;
        };
        delegate.get().didCompleteWithError = ^(_WKDataTask *, NSError *error) {
            EXPECT_TRUE(receivedData);
            EXPECT_TRUE(receivedBasicAuthChallenge);
            EXPECT_TRUE(receivedServerTrustChallenge);
            EXPECT_NULL(error);
            done = true;
        };
    }];
    Util::run(&done);
}

void sendLoop(TestWebKitAPI::Connection connection, bool& sentWithError)
{
    Vector<uint8_t> bytes(FillWith { }, 1000, 0);
    connection.sendAndReportError(WTF::move(bytes), [&, connection] (bool sawError) {
        if (sawError)
            sentWithError = true;
        else
            sendLoop(connection, sentWithError);
    });
}

TEST(_WKDataTask, Cancel)
{
    using namespace TestWebKitAPI;
    bool sentWithError { false };
    HTTPServer server([&] (Connection connection) {
        connection.receiveHTTPRequest([&, connection] (Vector<char>&&) {
            constexpr auto header = "HTTP/1.1 200 OK\r\n\r\n"_s;
            connection.send(header, [&, connection] {
                sendLoop(connection, sentWithError);
            });
        });
    });

    RetainPtr webView = adoptNS([WKWebView new]);
    [webView _dataTaskWithRequest:server.request() completionHandler:^(_WKDataTask *task) {
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        delegate.get().didReceiveResponse = ^(_WKDataTask *task, NSURLResponse *response, void (^decisionHandler)(_WKDataTaskResponsePolicy)) {
            decisionHandler(_WKDataTaskResponsePolicyAllow);
            dispatch_async(mainDispatchQueueSingleton(), ^{
                EXPECT_NOT_NULL(task.delegate);
                [task cancel];
                EXPECT_NULL(task.delegate);
            });
        };
    }];
    Util::run(&sentWithError);

    __block bool completed { false };
    [webView _dataTaskWithRequest:server.request() completionHandler:^(_WKDataTask *task) {
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        delegate.get().didReceiveResponse = ^(_WKDataTask *task, NSURLResponse *response, void (^decisionHandler)(_WKDataTaskResponsePolicy)) {
            decisionHandler(_WKDataTaskResponsePolicyCancel);
        };
        delegate.get().didCompleteWithError = ^(_WKDataTask *, NSError *error) {
            EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
            EXPECT_EQ(error.code, NSURLErrorCancelled);
            completed = true;
        };
    }];
    Util::run(&completed);
}

TEST(_WKDataTask, Redirect)
{
    using namespace TestWebKitAPI;
    HTTPServer server { {
        { "/"_s, { 301, { { "Location"_s, "/redirectTarget"_s }, { "Custom-Name"_s, "Custom-Value"_s } } } },
        { "/redirectTarget"_s, { "hi"_s } },
    } };
    RetainPtr webView = adoptNS([WKWebView new]);
    RetainPtr<NSURLRequest> serverRequest = server.request();
    __block bool receivedData { false };
    [webView _dataTaskWithRequest:serverRequest.get() completionHandler:^(_WKDataTask *task) {
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        delegate.get().willPerformHTTPRedirection = ^(_WKDataTask *task, NSHTTPURLResponse *response, NSURLRequest *request, void(^decisionHandler)(_WKDataTaskRedirectPolicy)) {
            EXPECT_WK_STREQ(serverRequest.get().URL.absoluteString, response.URL.absoluteString);
            EXPECT_WK_STREQ([serverRequest.get().URL.absoluteString stringByAppendingString:@"redirectTarget"], request.URL.absoluteString);
            EXPECT_WK_STREQ([response valueForHTTPHeaderField:@"Custom-Name"], "Custom-Value");
            decisionHandler(_WKDataTaskRedirectPolicyAllow);
        };
        delegate.get().didReceiveData = ^(_WKDataTask *, NSData *data) {
            EXPECT_EQ(data.length, strlen("hi"));
            EXPECT_TRUE(!memcmp(data.bytes, "hi", data.length));
            receivedData = true;
        };
    }];
    Util::run(&receivedData);
    
    __block bool completed { false };
    __block bool receivedResponse { false };
    [webView _dataTaskWithRequest:serverRequest.get() completionHandler:^(_WKDataTask *task) {
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        delegate.get().willPerformHTTPRedirection = ^(_WKDataTask *task, NSHTTPURLResponse *response, NSURLRequest *request, void(^decisionHandler)(_WKDataTaskRedirectPolicy)) {
            decisionHandler(_WKDataTaskRedirectPolicyCancel);
        };
        delegate.get().didReceiveResponse = ^(_WKDataTask *task, NSURLResponse *response, void (^decisionHandler)(_WKDataTaskResponsePolicy)) {
            EXPECT_WK_STREQ(response.URL.absoluteString, serverRequest.get().URL.absoluteString);
            EXPECT_EQ(((NSHTTPURLResponse *)response).statusCode, 301);
            receivedResponse = true;
            decisionHandler(_WKDataTaskResponsePolicyAllow);
        };
        delegate.get().didCompleteWithError = ^(_WKDataTask *, NSError *error) {
            EXPECT_TRUE(receivedResponse);
            EXPECT_NULL(error);
            completed = true;
        };
    }];
    Util::run(&completed);
}

TEST(_WKDataTask, CrashDuringCreation)
{
    using namespace TestWebKitAPI;
    HTTPServer server(HTTPServer::respondWithOK);
    RetainPtr webView = adoptNS([WKWebView new]);
    __block bool done = false;
    [webView _dataTaskWithRequest:server.request() completionHandler:^(_WKDataTask *task) {
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        delegate.get().didCompleteWithError = ^(_WKDataTask *, NSError *error) {
            EXPECT_NOT_NULL(error);
            done = true;
        };
    }];
    auto* dataStore = webView.get().configuration.websiteDataStore;
    while (!dataStore._networkProcessIdentifier)
        Util::spinRunLoop();
    [dataStore _terminateNetworkProcess];
    Util::run(&done);
}

TEST(_WKDataTask, Crash)
{
    using namespace TestWebKitAPI;
    HTTPServer server(HTTPServer::respondWithOK);
    RetainPtr webView = adoptNS([WKWebView new]);

    __block bool done = false;
    [webView _dataTaskWithRequest:server.request() completionHandler:^(_WKDataTask *task) {
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        delegate.get().didReceiveResponse = ^(_WKDataTask *task, NSURLResponse *response, void (^decisionHandler)(_WKDataTaskResponsePolicy)) {
            kill(webView.get().configuration.websiteDataStore._networkProcessIdentifier, SIGKILL);
            decisionHandler(_WKDataTaskResponsePolicyAllow);
        };
        delegate.get().didCompleteWithError = ^(_WKDataTask *, NSError *error) {
            EXPECT_WK_STREQ(error.domain, WebKitErrorDomain);
            EXPECT_EQ(error.code, 300);
            done = true;
        };
    }];
    Util::run(&done);
}

TEST(_WKDataTask, Blob)
{
    __block bool done { false };
    RetainPtr webView = adoptNS([WKWebView new]);
    NSString *html = @"<script>alert(window.URL.createObjectURL(new Blob(['Blob hello'], {type: 'application/octet-stream'})));</script>";
    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    NSString *url = [webView _test_waitForAlert];
    NSURLRequest *request = [NSURLRequest requestWithURL:[NSURL URLWithString:url]];
    [webView _dataTaskWithRequest:request completionHandler:^(_WKDataTask *task) {
        RetainPtr delegate = adoptNS([TestDataTaskDelegate new]);
        task.delegate = delegate.get();
        __block bool receivedResponse = false;
        delegate.get().didReceiveResponse = ^(_WKDataTask *, NSURLResponse *response, void (^decisionHandler)(_WKDataTaskResponsePolicy)) {
            receivedResponse = true;
            decisionHandler(_WKDataTaskResponsePolicyAllow);
        };
        __block bool receivedData = false;
        delegate.get().didReceiveData = ^(_WKDataTask *, NSData *data) {
            EXPECT_TRUE(receivedResponse);
            RetainPtr dataString = adoptNS([[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]);
            EXPECT_WK_STREQ(dataString.get(), "Blob hello");
            receivedData = true;
        };
        delegate.get().didCompleteWithError = ^(_WKDataTask *, NSError *error) {
            EXPECT_TRUE(receivedData);
            EXPECT_NULL(error);
            done = true;
        };
    }];
    TestWebKitAPI::Util::run(&done);
}

#endif // HAVE(NSURLSESSION_TASK_DELEGATE)

TEST(WKWebView, CrossOriginDoubleRedirectAuthentication)
{
    using namespace TestWebKitAPI;
    bool done { false };

    auto hasAuthorizationHeaderField = [] (const Vector<char>& request) {
        return contains(request.span(), "Authorization: TestValue\r\n"_span);
    };

    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "http://example.com/original-target"_s) {
                EXPECT_TRUE(hasAuthorizationHeaderField(request));
                co_await connection.awaitableSend(HTTPResponse(302, { { "Location"_s, "http://not-example.com/first-redirect"_s } }, { }).serialize());
            } else if (path == "http://not-example.com/first-redirect"_s) {
                EXPECT_FALSE(hasAuthorizationHeaderField(request));
                co_await connection.awaitableSend(HTTPResponse(302, { { "Location"_s, "http://not-example.com/second-redirect"_s } }, { }).serialize());
            } else if (path == "http://not-example.com/second-redirect"_s) {
                EXPECT_FALSE(hasAuthorizationHeaderField(request));
                done = true;
            } else
                EXPECT_FALSE(true);
        }
    });

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setProxyConfiguration:@{
        (NSString *)kCFStreamPropertyHTTPProxyHost: @"127.0.0.1",
        (NSString *)kCFStreamPropertyHTTPProxyPort: @(server.port())
    }];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];

    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:@"http://example.com/original-target"]];
    [request setValue:@"TestValue" forHTTPHeaderField:@"Authorization"];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSZeroRect configuration:viewConfiguration.get()]);
    [webView loadRequest:request];
    Util::run(&done);
}

static constexpr auto mainBytes = R"TESTRESOURCE(
<script>
function terminateWorker()
{
    worker.terminate();
    worker = null;
}

var worker = new Worker('worker.js');
worker.onerror = (event) => {
    window.webkit.messageHandlers.testHandler.postMessage(event);
};
worker.onmessage = (event) => {
    window.webkit.messageHandlers.testHandler.postMessage(event.data);
};
</script>
)TESTRESOURCE"_s;

static constexpr auto networkProcessWorkerBytes = R"TESTRESOURCE(
caches.open("test").then(() => {
    self.postMessage('cache is opened');
}, () => {
    self.postMessage('cache cannot be opened');
});
)TESTRESOURCE"_s;

TEST(NetworkProcess, DoNotLaunchForDOMCacheDestruction)
{
    networkProcessReceivedMessage = false;
    networkProcessReceivedMessagesVector.clear();

    TestWebKitAPI::HTTPServer server({
        { "/"_s, { mainBytes } },
        { "/worker.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, networkProcessWorkerBytes } }
    });
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration.get().websiteDataStore _setResourceLoadStatisticsEnabled:NO];
    RetainPtr messageHandler = adoptNS([[NetworkProcessTestMessageHandler alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:messageHandler.get() name:@"testHandler"];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);
    [webView loadRequest:server.request()];
    EXPECT_WK_STREQ(@"cache is opened", (NSString *)[waitAndGetNextMessage() body]);
    EXPECT_TRUE([configuration.get().websiteDataStore _networkProcessExists]);

    kill(configuration.get().websiteDataStore._networkProcessIdentifier, SIGKILL);
    while ([configuration.get().websiteDataStore _networkProcessExists])
        TestWebKitAPI::Util::spinRunLoop();

    // Unregister service worker client.
    bool done = false;
    [webView evaluateJavaScript:@"terminateWorker()" completionHandler:[&] (id result, NSError *error) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    [configuration.get().processPool _garbageCollectJavaScriptObjectsForTesting];

    TestWebKitAPI::Util::spinRunLoop(50);
    EXPECT_FALSE([configuration.get().websiteDataStore _networkProcessExists]);
}

TEST(NetworkProcess, CustomSchemeWasPrivateRelayed)
{
    [TestProtocol registerWithScheme:@"custom"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600)]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"custom://test"]]];

    EXPECT_EQ(NO, [webView _wasPrivateRelayed]);

    [TestProtocol unregister];
}

TEST(NetworkProcess, URLSchemeHandlerWasPrivateRelayed)
{
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    [handler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
        auto result = @"<html></html>";
        auto type = @"text/html";

        RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:type expectedContentLength:[result length] textEncodingName:nil]);
        [task didReceiveResponse:response.get()];
        [task didReceiveData:[result dataUsingEncoding:NSUTF8StringEncoding]];
        [task didFinish];
    }];

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"custom"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);

    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"custom://test"]]];

    EXPECT_EQ(NO, [webView _wasPrivateRelayed]);
}

#if HAVE(NETWORK_RESOLUTION_FAILURE_REPORT) && USE(APPLE_INTERNAL_SDK)

TEST(NetworkProcess, NavigationErrorIncludesNetworkResolutionReport)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600)]);
    RetainPtr navigationDelegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:navigationDelegate];

    // .invalid is guaranteed never to resolve (RFC 6761), so CFNetwork attaches a resolution report to the error.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://doesnotexist.invalid/"]]];
    RetainPtr error = [navigationDelegate waitForDidFailProvisionalNavigation];

    EXPECT_WK_STREQ([error domain], NSURLErrorDomain);
    EXPECT_EQ([error code], NSURLErrorCannotFindHost);

    RetainPtr report = dynamic_objc_cast<NSDictionary>([[error userInfo] objectForKey:@"networkResolutionReport"]);
    ASSERT_NOT_NULL(report);
    EXPECT_TRUE([[report objectForKey:@"dnsFailureReason"] isKindOfClass:NSString.class]);
    EXPECT_TRUE([[report objectForKey:@"provider"] isKindOfClass:NSString.class]);
    EXPECT_TRUE([[report objectForKey:@"interfaces"] isKindOfClass:NSArray.class]);
}

#endif // HAVE(NETWORK_RESOLUTION_FAILURE_REPORT) && USE(APPLE_INTERNAL_SDK)

#if ENABLE(IPC_TESTING_API)

static bool attackerReceivedMessage = false;
static bool attackerReady = false;
static RetainPtr<NSString> interceptedMessageName;

@interface BroadcastChannelSpoofMessageHandler : NSObject <WKScriptMessageHandler>
@end

@implementation BroadcastChannelSpoofMessageHandler
- (void)userContentController:(WKUserContentController *)userContentController didReceiveScriptMessage:(WKScriptMessage *)message
{
    NSString *body = [message body];
    if ([body isEqualToString:@"ready"])
        attackerReady = true;
    else if ([body hasPrefix:@"INTERCEPTED:"]) {
        interceptedMessageName = body;
        attackerReceivedMessage = true;
    }
}
@end

static RetainPtr<WKWebViewConfiguration> createConfigurationWithIPCTestingAPI()
{
    auto configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"IPCTestingAPIEnabled"]) {
            [[configuration preferences] _setEnabled:YES forFeature:feature];
            break;
        }
    }
    return configuration;
}

static constexpr auto attackerHTML = R"IPCRESOURCE(
<!DOCTYPE html><html><body>
<script src='/coreipc.js'></script>
<script>
if (!window.IPC)
    webkit.messageHandlers.test.postMessage('ready');
else {
    CoreIPC.Networking.NetworkBroadcastChannelRegistry.RegisterChannel(0, {
        origin: {
            topOrigin: {
                data: {
                    variantType: 'WebCore::SecurityOriginData::Tuple',
                    variant: { protocol: 'http', host: 'victim.example', port: { } }
                }
            },
            clientOrigin: {
                data: {
                    variantType: 'WebCore::SecurityOriginData::Tuple',
                    variant: { protocol: 'http', host: 'victim.example', port: { } }
                }
            }
        },
        name: 'secret'
    });

    IPC.addIncomingMessageListener('Networking', (msg) => {
        const postMsgName = IPC.messages.WebBroadcastChannelRegistry_PostMessageToRemote?.name;
        if (postMsgName && msg.name === postMsgName)
            webkit.messageHandlers.test.postMessage('INTERCEPTED:' + msg.name);
    });

    webkit.messageHandlers.test.postMessage('ready');
}
</script></body></html>"
)IPCRESOURCE"_s;

TEST(NetworkProcess, BroadcastChannelOriginSpoof)
{
    using namespace TestWebKitAPI;

    attackerReceivedMessage = false;
    attackerReady = false;
    interceptedMessageName = nil;

    // For the types involved in this attack, we need coreipc.js
    NSURL *coreIPCURL = [NSBundle.test_resourcesBundle URLForResource:@"coreipc" withExtension:@"js"];
    if (!coreIPCURL)
        coreIPCURL = [NSBundle.mainBundle URLForResource:@"coreipc" withExtension:@"js"];
    ASSERT_TRUE(coreIPCURL);
    NSString *coreIPCJS = [NSString stringWithContentsOfURL:coreIPCURL encoding:NSUTF8StringEncoding error:nil];

    HTTPServer server({
        { "/attacker.html"_s, { attackerHTML } },
        { "/coreipc.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, String(coreIPCJS) } },
    });

    auto configuration = createConfigurationWithIPCTestingAPI();

    auto messageHandler = adoptNS([[BroadcastChannelSpoofMessageHandler alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:messageHandler.get() name:@"test"];

    // The attacking page registers its connection to listen for broadcast channel messages
    // that it otherwise should not receive.
    auto attackerView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [attackerView loadRequest:server.request("/attacker.html"_s)];
    Util::run(&attackerReady);

    auto attackerPID = [attackerView _webProcessIdentifier];
    EXPECT_NE(attackerPID, 0);

    auto victimView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    NSString *victimHTML = @"<script>let bc = new BroadcastChannel('secret');</script>";
    [victimView synchronouslyLoadHTMLString:victimHTML baseURL:[NSURL URLWithString:@"http://victim.example/"]];

    auto victimPID = [victimView _webProcessIdentifier];
    EXPECT_NE(victimPID, 0);
    EXPECT_NE(attackerPID, victimPID);

    bool finishedRunningScript = false;
    [victimView evaluateJavaScript:@"bc.postMessage('sensitive-data')" completionHandler:[&](id, NSError *error) {
        EXPECT_TRUE(!error);
        finishedRunningScript = true;
    }];
    Util::run(&finishedRunningScript);

    // Wait for the attacker to receive the intercepted message.
    // If it doesn't happen within a second, it probably never will.
    Util::runFor(&attackerReceivedMessage, 1_s);

    EXPECT_FALSE([interceptedMessageName hasPrefix:@"INTERCEPTED:"]);
}

#endif // ENABLE(IPC_TESTING_API)
