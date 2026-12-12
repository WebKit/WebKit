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

#if WK_HAVE_C_SPI

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <JavaScriptCore/JSContext.h>
#import <WebCoreTestSupport/WebCoreTestSupport.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKFullscreenDelegate.h>
#import <wtf/RetainPtr.h>

class PreferredAudioBufferSize : public testing::Test {
public:
    void SetUp() override
    {
        configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        WKRetainPtr<WKContextRef> context = adoptWK(TestWebKitAPI::Util::createContextForInjectedBundleTest("InternalsInjectedBundleTest"));
        configuration.get().processPool = (WKProcessPool *)context.get();
        configuration.get().preferences._lowPowerVideoAudioBufferSizeEnabled = YES;
    }

    void createView()
    {
        webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:configuration.get() addToWindow:YES]);
    }

    double preferredAudioBufferSize() const
    {
        return [webView stringByEvaluatingJavaScript:@"window.internals.preferredAudioBufferSize()"].doubleValue;
    }

    double currentAudioBufferSize() const
    {
        return [webView stringByEvaluatingJavaScript:@"window.internals.currentAudioBufferSize()"].doubleValue;
    }

    double waitForPreferredAudioBufferSize(double expectedAudioBufferSize) const
    {
        TestWebKitAPI::Util::waitFor([&] {
            return preferredAudioBufferSize() == expectedAudioBufferSize;
        });
        return preferredAudioBufferSize();
    }

    void runPlayingTestWithPageNamed(NSString* name, double expectedAudioBufferSize)
    {
        createView();
        __block bool isPlaying = false;
        [webView performAfterReceivingMessage:@"playing" action:^() { isPlaying = true; }];
        [webView synchronouslyLoadTestPageNamed:name];
        TestWebKitAPI::Util::run(&isPlaying);
        EXPECT_EQ(expectedAudioBufferSize, waitForPreferredAudioBufferSize(expectedAudioBufferSize));
    }

    RetainPtr<WKWebViewConfiguration> configuration;
    RetainPtr<TestWKWebView> webView;
    bool isPlaying { false };
};

TEST_F(PreferredAudioBufferSize, Empty)
{
    createView();
    [webView synchronouslyLoadHTMLString:@""];
    EXPECT_EQ(512, preferredAudioBufferSize());
}

TEST_F(PreferredAudioBufferSize, AudioElement)
{
    runPlayingTestWithPageNamed(@"audio-only", 512);
}

TEST_F(PreferredAudioBufferSize, PausedVideoWithoutAudio)
{
    runPlayingTestWithPageNamed(@"video-without-audio", 4096);
    [webView stringByEvaluatingJavaScript:@"document.getElementsByTagName('video')[0].pause()"];
    TestWebKitAPI::Util::waitFor([&] {
        return currentAudioBufferSize() == 512;
    });
    EXPECT_EQ(512, currentAudioBufferSize());
}

TEST_F(PreferredAudioBufferSize, VideoWithoutAudioWithPausedVideoInOtherProcess)
{
    createView();
    RetainPtr pausedWebView = webView;
    __block bool isPlaying = false;
    [pausedWebView performAfterReceivingMessage:@"playing" action:^() { isPlaying = true; }];
    [pausedWebView synchronouslyLoadTestPageNamed:@"video-without-audio"];
    TestWebKitAPI::Util::run(&isPlaying);
    [pausedWebView stringByEvaluatingJavaScript:@"document.getElementsByTagName('video')[0].pause()"];

    // The GPU process applies the smallest size any web process asks for, so the paused video must not ask for one.
    configuration.get().userContentController = adoptNS([[WKUserContentController alloc] init]).get();
    runPlayingTestWithPageNamed(@"video-without-audio", 4096);
    EXPECT_NE([pausedWebView _webProcessIdentifier], [webView _webProcessIdentifier]);
    TestWebKitAPI::Util::waitFor([&] {
        return currentAudioBufferSize() == 4096;
    });
    EXPECT_EQ(4096, currentAudioBufferSize());
}

TEST_F(PreferredAudioBufferSize, VideoWithoutAudioBesideAudioElementInOtherProcess)
{
    runPlayingTestWithPageNamed(@"audio-only", 512);
    RetainPtr audibleWebView = webView;

    // The audio element asks for the default, which the GPU process takes over the video's low power size.
    configuration.get().userContentController = adoptNS([[WKUserContentController alloc] init]).get();
    runPlayingTestWithPageNamed(@"video-without-audio", 4096);
    EXPECT_NE([audibleWebView _webProcessIdentifier], [webView _webProcessIdentifier]);
    // Give the video's request time to reach the GPU process, which applies it within a few ms when nothing holds the size.
    TestWebKitAPI::Util::runFor(0.5_s);
    EXPECT_EQ(512, currentAudioBufferSize());

    // Once the audio pauses, the video's request applies.
    [audibleWebView stringByEvaluatingJavaScript:@"document.getElementsByTagName('audio')[0].pause()"];
    TestWebKitAPI::Util::waitFor([&] {
        return currentAudioBufferSize() == 4096;
    });
    EXPECT_EQ(4096, currentAudioBufferSize());
}

TEST_F(PreferredAudioBufferSize, WebAudio)
{
    runPlayingTestWithPageNamed(@"web-audio-only", 128);
}

TEST_F(PreferredAudioBufferSize, VideoOnly)
{
    runPlayingTestWithPageNamed(@"video-without-audio", 4096);
}

// rdar://136784916
#if PLATFORM(MAC)
TEST_F(PreferredAudioBufferSize, DISABLED_VideoWithAudio)
#else
TEST_F(PreferredAudioBufferSize, VideoWithAudio)
#endif
{
    runPlayingTestWithPageNamed(@"video-with-audio", 512);
}

TEST_F(PreferredAudioBufferSize, AudioWithWebAudio)
{
    runPlayingTestWithPageNamed(@"audio-with-web-audio", 128);
}

TEST_F(PreferredAudioBufferSize, VideoWithAudioAndWebAudio)
{
    runPlayingTestWithPageNamed(@"video-with-audio-and-web-audio", 128);
}

#endif // WK_HAVE_C_SPI
