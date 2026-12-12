/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#if PLATFORM(IOS) && ENABLE(VIDEO_PRESENTATION_MODE) && HAVE(AVKIT)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <AVFoundation/AVFoundation.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <wtf/RetainPtr.h>
#import <wtf/Seconds.h>

static bool projectedVideoDidEnterFullscreen;
static bool projectedVideoDidExitFullscreen;
static bool projectedVideoDidEnterStandby;

@interface ProjectedVideoUIDelegate : NSObject <WKUIDelegate>
@end

@implementation ProjectedVideoUIDelegate

- (void)_webViewDidEnterFullscreen:(WKWebView *)webView
{
    projectedVideoDidEnterFullscreen = true;
}

- (void)_webViewDidExitFullscreen:(WKWebView *)webView
{
    projectedVideoDidExitFullscreen = true;
}

- (void)_webViewDidEnterStandbyForTesting:(WKWebView *)webView
{
    projectedVideoDidEnterStandby = true;
}

@end

namespace TestWebKitAPI {

static NSString *projectedVideoMarkup = @"<meta name=viewport content=\"width=device-width, viewport-fit=cover\">"
    "<body style='margin:0'>"
    "<video id=video src=video-with-audio.mp4 playsinline loop controls style='display:block;width:320px;height:240px'></video>"
    "<canvas id=canvas width=64 height=64 style='display:block;width:320px;height:240px'></canvas>"
    "</body>";

static NSString *projectedVideoSetupFunction = @"const video = document.getElementById('video');"
    "if (video.readyState < HTMLMediaElement.HAVE_METADATA)"
    "    await new Promise(resolve => video.addEventListener('loadedmetadata', resolve, { once: true }));"
    "const canvas = document.getElementById('canvas');"
    "const gl = canvas.getContext('webgl');"
    "if (!gl)"
    "    return 'no webgl context';"
    "gl.clearColor(0, 1, 0, 1);"
    "gl.clear(gl.COLOR_BUFFER_BIT);"
    "gl.finish();"
    "await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));"
    "if (!(internals.layerIDForElement(canvas, 'canvas-contents') > 0))"
    "    return 'canvas has no contents layer';"
    "window.projectedVideo = video;"
    "window.projectedCanvas = canvas;"
    "window.projectedHost = internals.controlsHostForMediaElement(video);"
    "if (!window.projectedHost)"
    "    return 'no media controls host';"
    "return 'ready';";

static RetainPtr<TestWKWebView> createProjectedVideoWebView(ProjectedVideoUIDelegate *delegate)
{
    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration setAllowsInlineMediaPlayback:YES];
    [configuration preferences].elementFullscreenEnabled = YES;

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 390, 844) configuration:configuration.get()]);
    [webView setUIDelegate:delegate];
    [webView synchronouslyLoadHTMLString:projectedVideoMarkup];

    return webView;
}

static id projectionStateValue(TestWKWebView *webView, NSString *key)
{
    id value = [[webView _videoProjectionStateForTesting] objectForKey:key];
    return [value isKindOfClass:NSNull.class] ? nil : value;
}

static bool projectionStateFlag(TestWKWebView *webView, NSString *key)
{
    return [[[webView _videoProjectionStateForTesting] objectForKey:key] boolValue];
}

static CALayer *projectionStateLayer(TestWKWebView *webView, NSString *key)
{
    return (CALayer *)projectionStateValue(webView, key);
}

static NSString *projectionStateString(TestWKWebView *webView, NSString *key)
{
    return (NSString *)projectionStateValue(webView, key);
}

static int reportedViewportWidth(TestWKWebView *webView)
{
    return [[webView objectByEvaluatingJavaScript:@"projectedHost.projectionViewportWidth"] intValue];
}

static int reportedViewportHeight(TestWKWebView *webView)
{
    return [[webView objectByEvaluatingJavaScript:@"projectedHost.projectionViewportHeight"] intValue];
}

static double projectionStateDouble(TestWKWebView *webView, NSString *key)
{
    return [(NSNumber *)projectionStateValue(webView, key) doubleValue];
}

static double liveCameraValue(TestWKWebView *webView, NSString *property)
{
    return [[webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"projectedVideo.%@", property]] doubleValue];
}

TEST(ProjectedVideo, FullscreenSubstitution)
{
    if (![NSBundle.mainBundle.bundleIdentifier isEqualToString:@"org.webkit.TestWebKitAPI"])
        return;

    RetainPtr delegate = adoptNS([[ProjectedVideoUIDelegate alloc] init]);
    RetainPtr webView = createProjectedVideoWebView(delegate.get());

    EXPECT_WK_STREQ("ready", (NSString *)[webView objectByCallingAsyncFunction:projectedVideoSetupFunction withArguments:@{ }]);

    [webView objectByEvaluatingJavaScript:@"projectedHost.projectionFrameDidRender(projectedCanvas)"];

    EXPECT_FALSE(projectionStateFlag(webView.get(), @"substituting"));
    EXPECT_FALSE(projectionStateFlag(webView.get(), @"videoViewHidden"));
    EXPECT_EQ(0, reportedViewportWidth(webView.get()));
    EXPECT_EQ(0, reportedViewportHeight(webView.get()));

    projectedVideoDidEnterFullscreen = false;
    [webView objectByEvaluatingJavaScript:@"projectedVideo.play()"];
    [webView objectByEvaluatingJavaScript:@"projectedVideo.webkitSetPresentationMode('fullscreen')"];
    ASSERT_TRUE(Util::runFor(&projectedVideoDidEnterFullscreen, 10_s));

    ASSERT_TRUE(projectionStateFlag(webView.get(), @"substituting"));
    EXPECT_TRUE(projectionStateFlag(webView.get(), @"hasProjectionLayerID"));
    EXPECT_TRUE(projectionStateFlag(webView.get(), @"videoViewHidden"));

    RetainPtr<CALayer> projectionLayer = projectionStateLayer(webView.get(), @"projectionLayer");
    ASSERT_TRUE(!!projectionLayer);
    EXPECT_TRUE(projectionStateLayer(webView.get(), @"videoSublayer") == projectionLayer.get());

    RetainPtr<CALayer> originalVideoSublayer = projectionStateLayer(webView.get(), @"originalVideoSublayer");
    ASSERT_TRUE(!!originalVideoSublayer);
    EXPECT_FALSE(originalVideoSublayer.get() == projectionLayer.get());

    EXPECT_WK_STREQ(AVLayerVideoGravityResize, projectionStateString(webView.get(), @"playerLayerVideoGravity"));
    EXPECT_WK_STREQ(AVLayerVideoGravityResize, projectionStateString(webView.get(), @"playerViewControllerVideoGravity"));

    EXPECT_TRUE(projectionStateFlag(webView.get(), @"hasCameraGestures"));
    EXPECT_TRUE(projectionStateFlag(webView.get(), @"cameraGestureHostedOnOverlay"));
    EXPECT_TRUE(projectionStateFlag(webView.get(), @"cameraGestureHasPan"));
    EXPECT_TRUE(projectionStateFlag(webView.get(), @"cameraGestureHasPinch"));
    EXPECT_GT(projectionStateDouble(webView.get(), @"cameraGestureHostViewWidth"), 0);
    EXPECT_GT(projectionStateDouble(webView.get(), @"cameraGestureHostViewHeight"), 0);

    RetainPtr<NSString> capturedVideoGravity = projectionStateString(webView.get(), @"capturedVideoGravity");
    RetainPtr<NSString> capturedViewControllerVideoGravity = projectionStateString(webView.get(), @"capturedViewControllerVideoGravity");
    EXPECT_WK_STREQ(AVLayerVideoGravityResizeAspect, capturedVideoGravity.get());
    EXPECT_WK_STREQ(AVLayerVideoGravityResizeAspect, capturedViewControllerVideoGravity.get());

    ASSERT_TRUE(Util::waitFor([&] {
        return reportedViewportWidth(webView.get()) > 0;
    }));
    CGSize lastSentViewportSize = CGSizeMake([(NSNumber *)projectionStateValue(webView.get(), @"lastSentViewportWidth") doubleValue], [(NSNumber *)projectionStateValue(webView.get(), @"lastSentViewportHeight") doubleValue]);
    EXPECT_EQ(static_cast<int>(lastSentViewportSize.width), reportedViewportWidth(webView.get()));
    EXPECT_EQ(static_cast<int>(lastSentViewportSize.height), reportedViewportHeight(webView.get()));
    EXPECT_NE(320, reportedViewportWidth(webView.get()));

    [webView objectByEvaluatingJavaScript:@"projectedHost.projectionRendererDidStop()"];
    ASSERT_TRUE(Util::waitFor([&] {
        return !projectionStateFlag(webView.get(), @"substituting");
    }));

    EXPECT_FALSE(projectionStateFlag(webView.get(), @"hasProjectionLayerID"));
    EXPECT_FALSE(projectionStateFlag(webView.get(), @"videoViewHidden"));
    EXPECT_TRUE(projectionStateLayer(webView.get(), @"videoSublayer") == originalVideoSublayer.get());
    EXPECT_WK_STREQ(capturedVideoGravity.get(), projectionStateString(webView.get(), @"playerLayerVideoGravity"));
    EXPECT_WK_STREQ(capturedViewControllerVideoGravity.get(), projectionStateString(webView.get(), @"playerViewControllerVideoGravity"));
    ASSERT_TRUE(Util::waitFor([&] {
        return !reportedViewportWidth(webView.get());
    }));
    EXPECT_EQ(0, reportedViewportHeight(webView.get()));

    [webView objectByEvaluatingJavaScript:@"projectedHost.projectionFrameDidRender(projectedCanvas)"];
    ASSERT_TRUE(Util::waitFor([&] {
        return projectionStateFlag(webView.get(), @"substituting");
    }));

    EXPECT_TRUE(projectionStateFlag(webView.get(), @"videoViewHidden"));
    RetainPtr<CALayer> restartedProjectionLayer = projectionStateLayer(webView.get(), @"projectionLayer");
    ASSERT_TRUE(!!restartedProjectionLayer);
    EXPECT_TRUE(projectionStateLayer(webView.get(), @"videoSublayer") == restartedProjectionLayer.get());
    EXPECT_WK_STREQ(AVLayerVideoGravityResize, projectionStateString(webView.get(), @"playerLayerVideoGravity"));
    EXPECT_WK_STREQ(AVLayerVideoGravityResize, projectionStateString(webView.get(), @"playerViewControllerVideoGravity"));
    ASSERT_TRUE(Util::waitFor([&] {
        return reportedViewportWidth(webView.get()) > 0;
    }));

    projectedVideoDidExitFullscreen = false;
    [webView objectByEvaluatingJavaScript:@"projectedVideo.webkitSetPresentationMode('inline')"];
    ASSERT_TRUE(Util::runFor(&projectedVideoDidExitFullscreen, 10_s));

    ASSERT_TRUE(Util::waitFor([&] {
        return !projectionStateFlag(webView.get(), @"substituting");
    }));

    EXPECT_FALSE(projectionStateFlag(webView.get(), @"videoViewHidden"));
    EXPECT_FALSE(projectionStateFlag(webView.get(), @"hasProjectionLayerID"));
    EXPECT_FALSE(projectionStateFlag(webView.get(), @"hasCameraGestures"));

    RetainPtr<NSString> viewControllerVideoGravityAfterExit = projectionStateString(webView.get(), @"playerViewControllerVideoGravity");
    if (viewControllerVideoGravityAfterExit)
        EXPECT_WK_STREQ(capturedViewControllerVideoGravity.get(), viewControllerVideoGravityAfterExit.get());

    ASSERT_TRUE(Util::waitFor([&] {
        return !reportedViewportWidth(webView.get());
    }));
    EXPECT_EQ(0, reportedViewportHeight(webView.get()));
}

TEST(ProjectedVideo, FullscreenCameraReachesTheElement)
{
    if (![NSBundle.mainBundle.bundleIdentifier isEqualToString:@"org.webkit.TestWebKitAPI"])
        return;

    RetainPtr delegate = adoptNS([[ProjectedVideoUIDelegate alloc] init]);
    RetainPtr webView = createProjectedVideoWebView(delegate.get());

    EXPECT_WK_STREQ("ready", (NSString *)[webView objectByCallingAsyncFunction:projectedVideoSetupFunction withArguments:@{ }]);

    [webView objectByEvaluatingJavaScript:@"projectedHost.projectionFrameDidRender(projectedCanvas)"];

    EXPECT_FALSE([webView _setSpatialVideoCameraForTesting:10 pitch:20 fieldOfView:30]);

    projectedVideoDidEnterFullscreen = false;
    [webView objectByEvaluatingJavaScript:@"projectedVideo.play()"];
    [webView objectByEvaluatingJavaScript:@"projectedVideo.webkitSetPresentationMode('fullscreen')"];
    ASSERT_TRUE(Util::runFor(&projectedVideoDidEnterFullscreen, 10_s));
    ASSERT_TRUE(projectionStateFlag(webView.get(), @"substituting"));

    EXPECT_TRUE(projectionStateFlag(webView.get(), @"hasCamera"));
    EXPECT_EQ(0, projectionStateDouble(webView.get(), @"cameraYaw"));
    EXPECT_EQ(0, projectionStateDouble(webView.get(), @"cameraPitch"));
    EXPECT_EQ(80, projectionStateDouble(webView.get(), @"cameraFieldOfView"));

    EXPECT_TRUE([webView _setSpatialVideoCameraForTesting:42 pitch:-10 fieldOfView:70]);
    ASSERT_TRUE(Util::waitFor([&] {
        return liveCameraValue(webView.get(), @"yaw") == 42;
    }));

    EXPECT_EQ(42, liveCameraValue(webView.get(), @"yaw"));
    EXPECT_EQ(-10, liveCameraValue(webView.get(), @"pitch"));
    EXPECT_EQ(70, liveCameraValue(webView.get(), @"fieldOfView"));

    EXPECT_TRUE(projectionStateFlag(webView.get(), @"hasCamera"));
    EXPECT_EQ(42, projectionStateDouble(webView.get(), @"cameraYaw"));
    EXPECT_EQ(-10, projectionStateDouble(webView.get(), @"cameraPitch"));
    EXPECT_EQ(70, projectionStateDouble(webView.get(), @"cameraFieldOfView"));

    EXPECT_FALSE([webView _setSpatialVideoCameraForTesting:42 pitch:-10 fieldOfView:70]);

    EXPECT_TRUE([webView _setSpatialVideoCameraForTesting:7 pitch:-10 fieldOfView:70]);
    ASSERT_TRUE(Util::waitFor([&] {
        return liveCameraValue(webView.get(), @"yaw") == 7;
    }));

    projectedVideoDidExitFullscreen = false;
    [webView objectByEvaluatingJavaScript:@"projectedVideo.webkitSetPresentationMode('inline')"];
    ASSERT_TRUE(Util::runFor(&projectedVideoDidExitFullscreen, 10_s));
    ASSERT_TRUE(Util::waitFor([&] {
        return !projectionStateFlag(webView.get(), @"substituting");
    }));

    EXPECT_FALSE([webView _setSpatialVideoCameraForTesting:1 pitch:2 fieldOfView:3]);
    EXPECT_EQ(7, liveCameraValue(webView.get(), @"yaw"));
}

TEST(ProjectedVideo, NoSubstitutionInStandby)
{
    if (![NSBundle.mainBundle.bundleIdentifier isEqualToString:@"org.webkit.TestWebKitAPI"])
        return;

    RetainPtr delegate = adoptNS([[ProjectedVideoUIDelegate alloc] init]);
    RetainPtr webView = createProjectedVideoWebView(delegate.get());

    EXPECT_WK_STREQ("ready", (NSString *)[webView objectByCallingAsyncFunction:projectedVideoSetupFunction withArguments:@{ }]);

    [webView objectByEvaluatingJavaScript:@"projectedHost.projectionFrameDidRender(projectedCanvas)"];

    projectedVideoDidEnterStandby = false;
    [webView objectByEvaluatingJavaScript:@"projectedVideo.play()"];
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.body.requestFullscreen()"];
    ASSERT_TRUE(Util::runFor(&projectedVideoDidEnterStandby, 10_s));

    EXPECT_TRUE(projectionStateFlag(webView.get(), @"hasProjectionLayerID"));
    EXPECT_FALSE(projectionStateFlag(webView.get(), @"substituting"));
    EXPECT_FALSE(projectionStateFlag(webView.get(), @"videoViewHidden"));
    EXPECT_NULL(projectionStateLayer(webView.get(), @"projectionLayer"));
    EXPECT_EQ(0, reportedViewportWidth(webView.get()));
}

} // namespace TestWebKitAPI

#endif // PLATFORM(IOS) && ENABLE(VIDEO_PRESENTATION_MODE) && HAVE(AVKIT)
