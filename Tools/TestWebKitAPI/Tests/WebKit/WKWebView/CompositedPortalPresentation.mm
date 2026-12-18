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

#if ENABLE(GPU_PROCESS_MODEL)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <wtf/RetainPtr.h>

namespace TestWebKitAPI {

static RetainPtr<TestWKWebView> createWebViewWithModel(bool unifiedModelRenderingEnabled)
{
    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    setFeatureEnabled(configuration.get(), @"ModelElementEnabled", true);
    setFeatureEnabled(configuration.get(), @"WebGPUEnabled", true);
    setFeatureEnabled(configuration.get(), @"UnifiedModelRenderingEnabled", unifiedModelRenderingEnabled);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 600, 600) configuration:configuration.get() addToWindow:YES]);
    RetainPtr<NSURL> baseURL = [NSBundle.test_resourcesBundle URLForResource:@"cube" withExtension:@"usdz"].URLByDeletingLastPathComponent;
    [webView synchronouslyLoadHTMLString:@"<script>internals.disableModelLoadDelaysForTesting()</script>"
        "<model style='width: 300px; height: 300px'><source src='cube.usdz'></model>"
        "<script>document.querySelector('model').ready.then(() => { window.modelState = 'ready'; }, (error) => { window.modelState = 'failed: ' + error; });</script>" baseURL:baseURL.get()];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"window.modelState ?? ''"] length] > 0;
    }));
    EXPECT_WK_STREQ("ready", [webView stringByEvaluatingJavaScript:@"window.modelState ?? ''"]);
    return webView;
}

static unsigned long long modelContentsLayerID(TestWKWebView *webView)
{
    return [[webView objectByEvaluatingJavaScript:@"internals.layerIDForElement(document.querySelector('model'), 'canvas-contents')"] unsignedLongLongValue];
}

static bool waitForRenderedContents(TestWKWebView *webView)
{
    return Util::waitFor([&] {
        RetainPtr layerTree = [webView _caLayerTreeAsTextForLayerWithID:modelContentsLayerID(webView) options:_WKCALayerTreeAsTextOptionsIncludeContents];
        return [layerTree containsString:@"layer contents"];
    }, 200);
}

TEST(CompositedPortalPresentation, NoPresentationWithUnifiedModelRenderingDisabled)
{
    RetainPtr webView = createWebViewWithModel(false);
    EXPECT_NE(modelContentsLayerID(webView.get()), 0ull);
    EXPECT_TRUE(waitForRenderedContents(webView.get()));
    EXPECT_EQ([webView _modelPresentationsForTesting].count, 0u);
}

#if ENABLE(UNIFIED_MODEL_RENDERING)

static NSString *expectedPlatformContentClass()
{
#if PLATFORM(IOS_FAMILY)
    return @"WKCompositingView";
#else
    return @"WKCompositingLayer";
#endif
}

TEST(CompositedPortalPresentation, PresentsTheContentsLayer)
{
    RetainPtr webView = createWebViewWithModel(true);
    EXPECT_TRUE(waitForRenderedContents(webView.get()));

    RetainPtr presentations = [webView _modelPresentationsForTesting];
    ASSERT_EQ([presentations count], 1u);
    EXPECT_EQ([presentations.get()[0][@"layerID"] unsignedLongLongValue], modelContentsLayerID(webView.get()));
    EXPECT_WK_STREQ(presentations.get()[0][@"platformContentClass"], expectedPlatformContentClass());
}

TEST(CompositedPortalPresentation, RemovingTheModelRemovesThePresentation)
{
    RetainPtr webView = createWebViewWithModel(true);
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView _modelPresentationsForTesting].count == 1;
    }));

    [webView objectByEvaluatingJavaScript:@"document.querySelector('model').remove(); true"];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _modelPresentationsForTesting].count;
    }));
}

TEST(CompositedPortalPresentation, KeepsThePresentationAcrossStrategyChanges)
{
    RetainPtr webView = createWebViewWithModel(true);
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView _modelPresentationsForTesting].count == 1;
    }));

    EXPECT_WK_STREQ([webView _modelRenderingStrategyForTesting], "composited");
    [webView _setModelRenderingStrategyForTesting:@"hosted"];
    [webView _setModelRenderingStrategyForTesting:@"composited"];
    EXPECT_EQ([webView _modelPresentationsForTesting].count, 1u);
    EXPECT_TRUE(waitForRenderedContents(webView.get()));
}

#endif // ENABLE(UNIFIED_MODEL_RENDERING)

} // namespace TestWebKitAPI

#endif // ENABLE(GPU_PROCESS_MODEL)
