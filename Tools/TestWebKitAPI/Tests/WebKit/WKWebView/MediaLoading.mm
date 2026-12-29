/*
 * Copyright (C) 2020-2022 Apple Inc. All rights reserved.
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

#include "config.h"

#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "TestURLSchemeHandler.h"
#import <WebKit/WKPreferencesRefPrivate.h>
#import <WebKit/WKRetainPtr.h>
#import <WebKit/WKString.h>
#import <WebKit/WKURLSchemeTask.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <wtf/MonotonicTime.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/text/MakeString.h>

#import <pal/cocoa/AVFoundationSoftLink.h>

#if ENABLE(VIDEO) && USE(AVFOUNDATION)

namespace TestWebKitAPI {

static String parseUserAgent(const Vector<char>& request)
{
    auto headers = String::fromUTF8(request.span()).split("\r\n"_s);
    auto index = headers.findIf([] (auto& header) { return header.startsWith("User-Agent:"_s); });
    if (index != notFound)
        return headers[index];
    return emptyString();
}

TEST(MediaLoading, UserAgentStringCRABS)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:configuration.get() addToWindow:YES]);
    webView.get().customUserAgent = @"TestWebKitAPI";

    bool receivedMediaRequest = false;

    HTTPServer server([&](Connection connection) mutable {
        connection.receiveHTTPRequest([&] (auto&& request) {
            auto userAgent = parseUserAgent(request);
            EXPECT_EQ("User-Agent: TestWebKitAPI"_s, userAgent);

            receivedMediaRequest = true;
        });
    });

    [webView loadHTMLString:[NSString stringWithFormat:@"<video src='http://127.0.0.1:%d/video.mp4' autoplay></video>", server.port()] baseURL:nil];

    Util::run(&receivedMediaRequest);
}

TEST(MediaLoading, UserAgentStringHLS)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:configuration.get() addToWindow:YES]);
    webView.get().customUserAgent = @"TestWebKitAPI";

    bool receivedManifestRequest = false;
    bool receivedMediaRequest = false;

    HTTPServer mediaServer([&](Connection connection) mutable {
        connection.receiveHTTPRequest([connection, &receivedMediaRequest] (Vector<char>&& request) {
            auto userAgent = parseUserAgent(request);
            EXPECT_EQ("User-Agent: TestWebKitAPI"_s, userAgent);
            receivedMediaRequest = true;
        });
    });
    auto mediaServerPort = mediaServer.port();

    HTTPServer manifestServer([&](Connection connection) mutable {
        connection.receiveHTTPRequest([connection, mediaServerPort, &receivedManifestRequest] (Vector<char>&& request) {
            auto userAgent = parseUserAgent(request);
            EXPECT_EQ("User-Agent: TestWebKitAPI"_s, userAgent);

            auto payload = makeString(
                "#EXTM3U\n"
                "#EXT-X-TARGETDURATION:6\n"
                "#EXT-X-VERSION:4\n"
                "#EXT-X-MEDIA-SEQUENCE:0\n"
                "#EXT-X-PLAYLIST-TYPE:VOD\n"
                "#EXTINF:6.0272,\n"
                "http://127.0.0.1:"_s, mediaServerPort, "/main1.ts\n"_s,
                "#EXT-X-ENDLIST\n"_s
            );

            connection.send(makeString("HTTP/1.1 200 OK\r\n"_s,
                "Content-Length: "_s, payload.length(), "\r\n"_s,
                "\r\n"_s,
                payload
            ));

            receivedManifestRequest = true;
        });
    });

    [webView loadHTMLString:[NSString stringWithFormat:@"<video src='http://127.0.0.1:%d/manifest.m3u8' autoplay></video>", manifestServer.port()] baseURL:nil];

    Util::run(&receivedMediaRequest);
}

constexpr auto videoPlayTestHTML ="<script>"
    "function createVideoElement() {"
        "let video = document.createElement('video');"
        "video.addEventListener('error', ()=>{alert('error')});"
        "video.addEventListener('playing', ()=>{alert('playing')});"
        "video.src='video.mp4';"
        "video.autoplay=1;"
        "document.body.appendChild(video);"
    "}"
"</script>"
"<body onload='createVideoElement()'></body>"_s;

static Vector<uint8_t> testVideoBytes()
{
    return makeVector([NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"mp4"]]);
}

static void runVideoTest(NSURLRequest *request, const char* expectedMessage)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:configuration.get() addToWindow:YES]);
    [webView loadRequest:request];
    EXPECT_WK_STREQ([webView _test_waitForAlert], expectedMessage);
}

TEST(MediaLoading, RangeRequestSynthesisWithContentLength)
{
    HTTPServer server({
        {"/"_s, { videoPlayTestHTML }},
        {"/video.mp4"_s, { testVideoBytes() }}
    });
    runVideoTest(server.request(), "playing");
    EXPECT_EQ(server.totalRequests(), 2u);
}

TEST(MediaLoading, RangeRequestSynthesisWithoutContentLength)
{
    size_t totalRequests { 0 };
    Function<void(Connection)> respondToRequests;
    respondToRequests = [&] (Connection connection) {
        connection.receiveHTTPRequest([&, connection] (Vector<char>&& request) {
            auto sendResponse = [&, connection] (HTTPResponse response, HTTPResponse::IncludeContentLength includeContentLength) {
                connection.send(response.serialize(includeContentLength), [connection] () mutable {
                    connection.terminate();
                });
            };
            totalRequests++;
            auto path = HTTPServer::parsePath(request);
            if (path == "/"_s)
                sendResponse({ videoPlayTestHTML }, HTTPResponse::IncludeContentLength::Yes);
            else if (path == "/video.mp4"_s)
                sendResponse(testVideoBytes(), HTTPResponse::IncludeContentLength::No);
            else
                ASSERT(path.isNull());
        });
    };

    HTTPServer server([&](Connection connection) {
        respondToRequests(connection);
    });
    runVideoTest(server.request(), "error");
    EXPECT_EQ(totalRequests, 2u);
}

TEST(MediaLoading, LockdownModeHLS)
{
    if (!PAL::canLoad_AVFoundation_AVURLAssetAllowableTypeCategoriesKey())
        return;
    
    constexpr auto hlsPlayTestHTML = "<script>"
        "function createVideoElement() {"
            "let video = document.createElement('video');"
            "video.addEventListener('error', () => { alert('error') });"
            "video.addEventListener('playing', () => { alert('playing') });"
            "video.src='video.m3u8';"
            "video.autoplay=1;"
            "document.body.appendChild(video);"
        "}"
    "</script>"
    "<body onload='createVideoElement()'></body>"_s;

    auto testTransportStreamBytes = [&] () -> Vector<uint8_t> {
        return makeVector([NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"start-offset" withExtension:@"ts"]]);
    };

    HTTPServer server({
        { "/"_s, { hlsPlayTestHTML } },
        { "/start-offset.ts"_s, { testTransportStreamBytes() } }
    });
    auto serverPort = server.port();
    auto m3u8Source = makeString(
        "#EXTM3U\n"_s,
        "#EXT-X-PLAYLIST-TYPE:EVENT\n"_s,
        "#EXT-X-VERSION:3\n"_s,
        "#EXT-X-MEDIA-SEQUENCE:0\n"_s,
        "#EXT-X-TARGETDURATION:8\n"_s,
        "#EXT-X-PROGRAM-DATE-TIME:1970-01-01T00:00:00.001Z\n"_s,
        "#EXTINF:6.0272,\n"_s,
        "http://127.0.0.1:"_s, serverPort, "/start-offset.ts\n"_s,
        "#EXTINF:6.0272,\n"_s,
        "http://127.0.0.1:"_s, serverPort, "/start-offset.ts\n"_s,
        "#EXTINF:6.0272,\n"_s,
        "http://127.0.0.1:"_s, serverPort, "/start-offset.ts\n"_s,
        "#EXTINF:6.0272,\n"_s,
        "http://127.0.0.1:"_s, serverPort, "/start-offset.ts\n"_s,
        "#EXTINF:6.0272,\n"_s,
        "http://127.0.0.1:"_s, serverPort, "/start-offset.ts\n"_s
    );
    server.addResponse("/video.m3u8"_s, { m3u8Source });

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setMediaTypesRequiringUserActionForPlayback:WKAudiovisualMediaTypeNone];
    configuration.get().defaultWebpagePreferences.lockdownModeEnabled = YES;
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:configuration.get() addToWindow:YES]);
    [webView loadRequest:server.request()];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "playing");
}

TEST(MediaLoading, UnansweredCustomSchemeRequestTimesOut)
{
    RetainPtr handler = adoptNS([[TestURLSchemeHandler alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"unanswered"];
    [configuration setMediaTypesRequiringUserActionForPlayback:WKAudiovisualMediaTypeNone];

    auto preferences = (__bridge WKPreferencesRef)[configuration preferences];
    WKPreferencesSetUInt32ValueForKeyForTesting(preferences, 500, adoptWK(WKStringCreateWithUTF8CString("MediaResourceLoadTimeoutForTesting")).get());

    __block RetainPtr<id<WKURLSchemeTask>> unansweredTask;
    __block bool receivedMediaRequest = false;
    __block MonotonicTime mediaRequestTime;

    [handler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
        if ([task.request.URL.path isEqualToString:@"/main.html"]) {
            NSString *html = @"<video autoplay muted "
                "onerror=\"window.webkit.messageHandlers.testHandler.postMessage('error')\" "
                "src='/video.mp4'></video>";
            RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"text/html" expectedContentLength:html.length textEncodingName:nil]);
            [task didReceiveResponse:response.get()];
            [task didReceiveData:[html dataUsingEncoding:NSUTF8StringEncoding]];
            [task didFinish];
            return;
        }

        // Deliberately never respond to the media request.
        unansweredTask = task;
        receivedMediaRequest = true;
        mediaRequestTime = MonotonicTime::now();
    }];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:configuration.get() addToWindow:YES]);

    __block bool receivedErrorEvent = false;
    [webView performAfterReceivingMessage:@"error" action:^{
        receivedErrorEvent = true;
    }];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"unanswered:///main.html"]]];

    Util::run(&receivedErrorEvent);
    // The default 10 second timeout ends in the same error.
    EXPECT_LT((MonotonicTime::now() - mediaRequestTime).seconds(), 5);
    EXPECT_TRUE(receivedMediaRequest);
    EXPECT_TRUE(!!unansweredTask);

    webView.get().UIDelegate = nil;
}

static constexpr auto autoplayWithSoundGestureHTML =
    "<video id='video' src='/video-with-audio.mp4' muted playsinline style='width:300px; height:200px'></video>"
    "<script>"
    "let video = document.getElementById('video');"
    "function unmuteAndPlayWithUserGesture()"
    "{"
        "video.muted = false;"
        "video.play();"
    "}"
    "function muteWithUserGesture()"
    "{"
        "video.muted = true;"
    "}"
    "function muteAfterZeroingVolumeWithUserGesture()"
    "{"
        "video.volume = 0;"
        "video.muted = true;"
    "}"
    "function pauseWithUserGesture()"
    "{"
        "video.pause();"
    "}"
    "function playWithUserGesture()"
    "{"
        "video.play();"
    "}"
    "function isPlayingWithSound()"
    "{"
        "return !video.paused && !video.muted && !!video.volume;"
    "}"
    "addEventListener('load', async () => {"
        "if (video.readyState < HTMLMediaElement.HAVE_METADATA) {"
            "await new Promise((resolve, reject) => {"
                "video.addEventListener('loadedmetadata', resolve, { once: true });"
                "video.addEventListener('error', reject, { once: true });"
            "}).catch(() => { });"
        "}"
        "alert(video.readyState < HTMLMediaElement.HAVE_METADATA ? 'no metadata' : 'ready');"
    "});"
    "</script>"_s;

static constexpr auto autoplayWithSoundTargetHTML =
    "<video id='video' src='/video-with-audio.mp4' playsinline style='width:300px; height:200px'></video>"
    "<script>"
    "let video = document.getElementById('video');"
    "addEventListener('load', async () => {"
        "if (video.readyState < HTMLMediaElement.HAVE_METADATA) {"
            "await new Promise((resolve, reject) => {"
                "video.addEventListener('loadedmetadata', resolve, { once: true });"
                "video.addEventListener('error', reject, { once: true });"
            "}).catch(() => { });"
        "}"
        "if (video.readyState < HTMLMediaElement.HAVE_METADATA) {"
            "alert('no metadata');"
            "return;"
        "}"
        "video.play().then(() => alert('played'), error => alert(error.name));"
    "});"
    "</script>"_s;

static constexpr auto autoplayWithSoundIframeHostHTML =
    "<iframe src='https://ads.example.com/second' style='width:300px; height:200px'></iframe>"_s;

static constexpr auto autoplayWithSoundGestureIframeHostHTML =
    "<iframe src='https://ads.example.com/first' style='width:300px; height:200px'></iframe>"_s;

static HTTPServer autoplayWithSoundTestServer()
{
    RetainPtr videoData = [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"video-with-audio" withExtension:@"mp4"]];
    return HTTPServer({
        { "/first"_s, { { { "Content-Type"_s, "text/html"_s } }, autoplayWithSoundGestureHTML } },
        { "/second"_s, { { { "Content-Type"_s, "text/html"_s } }, autoplayWithSoundTargetHTML } },
        { "/iframe-host"_s, { { { "Content-Type"_s, "text/html"_s } }, autoplayWithSoundIframeHostHTML } },
        { "/gesture-iframe-host"_s, { { { "Content-Type"_s, "text/html"_s } }, autoplayWithSoundGestureIframeHostHTML } },
        { "/video-with-audio.mp4"_s, { { { "Content-Type"_s, "video/mp4"_s } }, videoData.get() } },
    }, HTTPServer::Protocol::HttpsProxy);
}

class AutoplayWithSoundTester {
public:
    enum class AutoplayPolicy : bool { Default, Deny };

    explicit AutoplayWithSoundTester(AutoplayPolicy autoplayPolicy = AutoplayPolicy::Default)
        : m_server(autoplayWithSoundTestServer())
    {
        RetainPtr configuration = m_server.httpsProxyConfiguration();
        [configuration setMediaTypesRequiringUserActionForPlayback:WKAudiovisualMediaTypeAudio];
#if PLATFORM(IOS_FAMILY)
        // Without this, requiresFullscreenForVideoPlayback() denies before the quirk is consulted.
        [configuration setAllowsInlineMediaPlayback:YES];
#endif

        m_navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [m_navigationDelegate allowAnyTLSCertificate];

        if (autoplayPolicy == AutoplayPolicy::Deny) {
            m_navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
                preferences._autoplayPolicy = _WKWebsiteAutoplayPolicyDeny;
                decisionHandler(WKNavigationActionPolicyAllow, preferences);
            };
        }

        m_uiDelegate = adoptNS([TestUIDelegate new]);
        m_uiDelegate.get().runJavaScriptAlertPanelWithMessage = ^(WKWebView *, NSString *message, WKFrameInfo *, void (^completionHandler)(void)) {
            m_alertMessage = message;
            m_receivedAlert = true;
            completionHandler();
        };

        m_webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:configuration.get() addToWindow:YES]);
        [m_webView setNavigationDelegate:m_navigationDelegate.get()];
        [m_webView setUIDelegate:m_uiDelegate.get()];

#if PLATFORM(IOS_FAMILY)
        if (autoplayPolicy == AutoplayPolicy::Deny) {
            // Deny makes Document::requiresUserGestureForVideoPlayback() true, which on iOS also
            // adds RequireUserGestureForLoad, so neither video would ever load the metadata this
            // test needs. WKWebView sets this preference while initializing, so clear it after.
            auto preferences = (__bridge WKPreferencesRef)[configuration preferences];
            WKPreferencesSetBoolValueForKeyForTesting(preferences, false, adoptWK(WKStringCreateWithUTF8CString("RequiresUserGestureToLoadVideo")).get());
        }
#endif
    }

    TestWKWebView *webView() const { return m_webView.get(); }

    NSString *waitForAlert()
    {
        Util::run(&m_receivedAlert);
        m_receivedAlert = false;
        return m_alertMessage.autorelease();
    }

    void loadGesturePage()
    {
        [m_webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://www.cbssports.com/first"]]];
        EXPECT_WK_STREQ("ready", waitForAlert());

        // Audible playback is denied outright from a hidden page, before the quirk is consulted.
        EXPECT_WK_STREQ("visible", [m_webView objectByEvaluatingJavaScript:@"document.visibilityState"]);
    }

    void loadGesturePageInCrossOriginFrame()
    {
        [m_webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://www.cbssports.com/gesture-iframe-host"]]];
        EXPECT_WK_STREQ("ready", waitForAlert());
    }

    void waitUntilPlayingWithSound()
    {
        EXPECT_TRUE(Util::waitFor([&] {
            return [[m_webView objectByEvaluatingJavaScript:@"isPlayingWithSound()"] boolValue];
        }));
    }

private:
    HTTPServer m_server;
    RetainPtr<TestWKWebView> m_webView;
    RetainPtr<TestNavigationDelegate> m_navigationDelegate;
    RetainPtr<TestUIDelegate> m_uiDelegate;
    RetainPtr<NSString> m_alertMessage;
    bool m_receivedAlert { false };
};

TEST(MediaLoading, QuirkCarriesAutoplayWithSoundForwardAcrossNavigation)
{
    AutoplayWithSoundTester tester;
    tester.loadGesturePage();

    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"unmuteAndPlayWithUserGesture()"];
    [tester.webView() evaluateJavaScript:@"location.href = '/second'" completionHandler:nil];

    EXPECT_WK_STREQ("played", tester.waitForAlert());
}

TEST(MediaLoading, QuirkDoesNotCarryAutoplayWithSoundForwardIntoACrossOriginFrame)
{
    AutoplayWithSoundTester tester;
    tester.loadGesturePage();

    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"unmuteAndPlayWithUserGesture()"];

    [tester.webView() evaluateJavaScript:@"location.href = '/iframe-host'" completionHandler:nil];

    EXPECT_WK_STREQ("NotAllowedError", tester.waitForAlert());
}

TEST(MediaLoading, QuirkDoesNotArmAutoplayWithSoundFromACrossOriginFrame)
{
    AutoplayWithSoundTester tester;
    tester.loadGesturePageInCrossOriginFrame();

    RetainPtr childFrame = [tester.webView() firstChildFrame];
    ASSERT_TRUE(!!childFrame);
    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"unmuteAndPlayWithUserGesture()" inFrame:childFrame.get()];

    [tester.webView() evaluateJavaScript:@"location.href = '/second'" completionHandler:nil];

    EXPECT_WK_STREQ("NotAllowedError", tester.waitForAlert());
}

TEST(MediaLoading, QuirkDoesNotCarryAutoplayWithSoundForwardAcrossOrigins)
{
    AutoplayWithSoundTester tester;
    tester.loadGesturePage();

    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"unmuteAndPlayWithUserGesture()"];

    // Both hosts match the quirk, so only the origin check can deny this.
    [tester.webView() evaluateJavaScript:@"location.href = 'https://video.cbssports.com/second'" completionHandler:nil];

    EXPECT_WK_STREQ("NotAllowedError", tester.waitForAlert());
}

TEST(MediaLoading, QuirkDoesNotCarryAutoplayWithSoundForwardAcrossReload)
{
    AutoplayWithSoundTester tester;
    tester.loadGesturePage();

    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"unmuteAndPlayWithUserGesture()"];
    [tester.webView() evaluateJavaScript:@"location.href = '/second'" completionHandler:nil];
    EXPECT_WK_STREQ("played", tester.waitForAlert());

    [tester.webView() reload];
    EXPECT_WK_STREQ("NotAllowedError", tester.waitForAlert());
}

TEST(MediaLoading, QuirkDoesNotCarryAutoplayWithSoundForwardAfterUserMutes)
{
    AutoplayWithSoundTester tester;
    tester.loadGesturePage();

    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"unmuteAndPlayWithUserGesture()"];

    tester.waitUntilPlayingWithSound();
    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"muteWithUserGesture()"];

    [tester.webView() evaluateJavaScript:@"location.href = '/second'" completionHandler:nil];
    EXPECT_WK_STREQ("NotAllowedError", tester.waitForAlert());
}

TEST(MediaLoading, QuirkDoesNotCarryAutoplayWithSoundForwardAfterUserMutesWhilePaused)
{
    AutoplayWithSoundTester tester;
    tester.loadGesturePage();

    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"unmuteAndPlayWithUserGesture()"];

    tester.waitUntilPlayingWithSound();
    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"pauseWithUserGesture()"];
    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"muteWithUserGesture()"];

    [tester.webView() evaluateJavaScript:@"location.href = '/second'" completionHandler:nil];
    EXPECT_WK_STREQ("NotAllowedError", tester.waitForAlert());
}

TEST(MediaLoading, QuirkDoesNotCarryAutoplayWithSoundForwardAfterUserMutesAZeroVolumeElement)
{
    AutoplayWithSoundTester tester;
    tester.loadGesturePage();

    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"unmuteAndPlayWithUserGesture()"];

    tester.waitUntilPlayingWithSound();
    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"muteAfterZeroingVolumeWithUserGesture()"];

    [tester.webView() evaluateJavaScript:@"location.href = '/second'" completionHandler:nil];
    EXPECT_WK_STREQ("NotAllowedError", tester.waitForAlert());
}

TEST(MediaLoading, QuirkDoesNotCarryAutoplayWithSoundForwardAfterAPlayGestureAlone)
{
    AutoplayWithSoundTester tester;
    tester.loadGesturePage();

    [tester.webView() objectByEvaluatingJavaScript:@"video.muted = false"];
    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"playWithUserGesture()"];
    tester.waitUntilPlayingWithSound();

    [tester.webView() evaluateJavaScript:@"location.href = '/second'" completionHandler:nil];
    EXPECT_WK_STREQ("NotAllowedError", tester.waitForAlert());
}

TEST(MediaLoading, QuirkDoesNotOverrideAnExplicitDenyAutoplayPolicy)
{
    AutoplayWithSoundTester tester { AutoplayWithSoundTester::AutoplayPolicy::Deny };
    tester.loadGesturePage();

    [tester.webView() objectByEvaluatingJavaScriptWithUserGesture:@"unmuteAndPlayWithUserGesture()"];
    [tester.webView() evaluateJavaScript:@"location.href = '/second'" completionHandler:nil];

    EXPECT_WK_STREQ("NotAllowedError", tester.waitForAlert());
}

} // namespace TestWebKitAPI

#endif // ENABLE(VIDEO) && USE(AVFOUNDATION)
