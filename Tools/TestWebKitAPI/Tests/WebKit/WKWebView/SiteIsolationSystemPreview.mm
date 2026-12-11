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

#if (PLATFORM(IOS) || PLATFORM(VISION)) && USE(SYSTEM_PREVIEW)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestNSBundleExtras.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "InstanceMethodSwizzler.h"
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <wtf/BlockPtr.h>
#import <wtf/RetainPtr.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

#import <pal/ios/QuickLookSoftLink.h>

#if PLATFORM(IOS)
SPECIALIZE_OBJC_TYPE_TRAITS(QLPreviewController, PAL::getQLPreviewControllerClassSingleton())
#endif

@interface SiteIsolationSystemPreviewUIDelegate : NSObject <WKUIDelegatePrivate>
- (instancetype)initWithViewController:(UIViewController *)viewController;
@end

@implementation SiteIsolationSystemPreviewUIDelegate {
    RetainPtr<UIViewController> _viewController;
}

- (instancetype)initWithViewController:(UIViewController *)viewController
{
    if (!(self = [super init]))
        return nil;
    _viewController = viewController;
    return self;
}

- (UIViewController *)_presentingViewControllerForWebView:(WKWebView *)webView
{
    return _viewController.get();
}
@end

namespace TestWebKitAPI {

TEST(SiteIsolation, SystemPreviewActionTriggeredInCrossOriginIframe)
{
    RetainPtr modelData = [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"UnitBox" withExtension:@"usdz"]];
    HTTPResponse modelResponse { modelData.get() };
    modelResponse.setHeaderField("Content-Type"_s, "model/vnd.usdz+zip"_s);

    // The preview's own download rejects the test server's certificate, so the link points to a blob of the model.
    HTTPServer server({
        { "/mainframe"_s, { mainFrameTextWithCrossOriginIframe } },
        { "/iframe"_s, { "<a rel='ar'><img></a><script>"
            "const link = document.querySelector('a');"
            "link.addEventListener('message', event => { window.receivedAction = event.data });"
            "async function openPreview() { link.href = URL.createObjectURL(await (await fetch('/UnitBox.usdz')).blob()); link.click(); }"
            "</script>"_s } },
        { "/UnitBox.usdz"_s, modelResponse }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration _setSystemPreviewEnabled:YES];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    RetainPtr viewController = adoptNS([UIViewController new]);
    [viewController setView:webView.get()];
    RetainPtr uiDelegate = adoptNS([[SiteIsolationSystemPreviewUIDelegate alloc] initWithViewController:viewController.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block bool loaded = false;
    [webView _setSystemPreviewCompletionHandlerForLoadTesting:^(bool success) {
        EXPECT_TRUE(success);
        loaded = true;
    }];
    RetainPtr childFrame = [webView firstChildFrame];
    [webView objectByEvaluatingJavaScript:@"openPreview(); true" inFrame:childFrame.get()];
    Util::run(&loaded);

    [webView _triggerSystemPreviewActionForTesting];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.receivedAction ?? ''" inFrame:childFrame.get()] isEqualToString:@"_apple_ar_quicklook_button_tapped"];
    }));
}

// visionOS doesn't use QLPreviewController so this test is not relevant there.
#if !PLATFORM(VISION)
TEST(SiteIsolation, SystemPreviewRectIncludesCrossOriginIframePosition)
{
    RetainPtr modelData = [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"UnitBox" withExtension:@"usdz"]];
    HTTPResponse modelResponse { modelData };
    modelResponse.setHeaderField("Content-Type"_s, "model/vnd.usdz+zip"_s);

    HTTPServer server({
        { "/mainframe"_s, { "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'>"
            "<div style='height: 200px;'></div>"
            "<iframe src='https://webkit.org/iframe' style='display: block; margin-left: 50px; width: 300px; height: 300px; border: none;'></iframe>"
            "<div style='height: 2000px;'></div>"_s } },
        { "/iframe"_s, { "<body style='margin: 0'><a rel='ar'><img style='display: block; width: 100px; height: 100px;'></a><script>"
            "async function openPreview() { const link = document.querySelector('a'); link.href = URL.createObjectURL(await (await fetch('/UnitBox.usdz')).blob()); link.click(); }"
            "</script></body>"_s } },
        { "/UnitBox.usdz"_s, modelResponse }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr<QLPreviewController> previewController;
    auto swizzledPresentBlock = makeBlockPtr([&](id, UIViewController *controllerToPresent, BOOL, void (^)()) {
        if (auto *controller = dynamic_objc_cast<QLPreviewController>(controllerToPresent))
            previewController = controller;
    });
    InstanceMethodSwizzler presentSwizzler { UIViewController.class, @selector(presentViewController:animated:completion:), imp_implementationWithBlock(swizzledPresentBlock.get()) };

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration _setSystemPreviewEnabled:YES];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 400, 600));
    RetainPtr viewController = adoptNS([UIViewController new]);
    [viewController setView:webView];
    RetainPtr uiDelegate = adoptNS([[SiteIsolationSystemPreviewUIDelegate alloc] initWithViewController:viewController]);
    [webView setUIDelegate:uiDelegate];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    [webView scrollView].zoomScale = 2;
    [webView scrollView].contentOffset = CGPointMake(0, 100);
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"visualViewport.scale"] doubleValue] == 2
            && [[webView objectByEvaluatingJavaScript:@"visualViewport.pageTop"] doubleValue] == 50;
    }));
    [webView waitForNextPresentationUpdate];

    __block bool loaded = false;
    [webView _setSystemPreviewCompletionHandlerForLoadTesting:^(bool success) {
        EXPECT_TRUE(success);
        loaded = true;
    }];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE([childFrame _processIdentifier], [webView _webProcessIdentifier]);
    [webView objectByEvaluatingJavaScript:@"openPreview(); true" inFrame:childFrame];
    Util::run(&loaded);
    ASSERT_TRUE(previewController);

    UIView *sourceView = nil;
    CGRect frame = [[previewController delegate] previewController:previewController frameForPreviewItem:[previewController currentPreviewItem] inSourceView:&sourceView];
    EXPECT_EQ(sourceView, [viewController view]);

    // The thumbnail is at (0, 0) in the iframe, which is at (50, 200) in the main frame's document. The delegate returns
    // that rect in window coordinates.
    CGRect expectedFrame = CGRectIntegral([[webView wkContentView] convertRect:CGRectMake(50, 200, 100, 100) toView:nil]);
    EXPECT_TRUE(CGRectEqualToRect(frame, expectedFrame)) << "got " << NSStringFromCGRect(frame).UTF8String << ", expected " << NSStringFromCGRect(expectedFrame).UTF8String;
}
#endif // !PLATFORM(VISION)

} // namespace TestWebKitAPI

#endif // (PLATFORM(IOS) || PLATFORM(VISION)) && USE(SYSTEM_PREVIEW)
