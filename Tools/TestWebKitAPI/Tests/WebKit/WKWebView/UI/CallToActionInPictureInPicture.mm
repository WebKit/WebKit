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

#if PLATFORM(IOS) && ENABLE(MEDIA_SESSION_CALL_TO_ACTION)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <AVKit/AVKit.h>
#import <WebCore/PictureInPictureSupport.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <objc/message.h>
#import <wtf/RetainPtr.h>

static bool _didEnterPiP = false;

@interface CallToActionInPiPUIDelegate : NSObject <WKUIDelegate>
@end

@implementation CallToActionInPiPUIDelegate

- (void)_webView:(WKWebView *)webView hasVideoInPictureInPictureDidChange:(BOOL)value
{
    if (value)
        _didEnterPiP = true;
}

@end

namespace TestWebKitAPI {

static RetainPtr<TestWKWebView> createWebView()
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration preferences]._allowsPictureInPictureMediaPlayback = YES;
    [configuration setAllowsInlineMediaPlayback:YES];
    [configuration setMediaTypesRequiringUserActionForPlayback:WKAudiovisualMediaTypeAudio];
    return adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:configuration.get() addToWindow:YES]);
}

static RetainPtr<AVPlayerViewController> findPlayerViewController()
{
    UIScene *scene = UIApplication.sharedApplication.connectedScenes.anyObject;
    RELEASE_ASSERT([scene isKindOfClass:UIWindowScene.class]);

    for (UIWindow *window in [(UIWindowScene *)scene windows]) {
        RetainPtr viewControllerStack = adoptNS([[NSMutableArray alloc] initWithObjects:window.rootViewController, nil]);
        while ([viewControllerStack count]) {
            RetainPtr viewController = (UIViewController *)[viewControllerStack lastObject];
            [viewControllerStack removeLastObject];
            if ([viewController isKindOfClass:AVPlayerViewController.class])
                return (AVPlayerViewController *)viewController.get();
            [viewControllerStack addObjectsFromArray:[viewController childViewControllers]];
        }
    }
    return nil;
}

static SEL interstitialsSelector()
{
    return NSSelectorFromString(@"playerViewControllerInterstitialsForPictureInPicture:");
}

static SEL didStartInterstitialSelector()
{
    return NSSelectorFromString(@"playerViewController:didStartPictureInPictureInterstitial:configuration:");
}

static bool supportsInterstitials(AVPlayerViewController *playerViewController)
{
    id delegate = playerViewController.delegate;
    return [delegate respondsToSelector:interstitialsSelector()] && [delegate respondsToSelector:didStartInterstitialSelector()] && NSClassFromString(@"AVPictureInPictureInterstitialPresentationConfiguration");
}

static NSArray *pictureInPictureInterstitials(AVPlayerViewController *playerViewController)
{
    return ((NSArray * (*)(id, SEL, id))objc_msgSend)(playerViewController.delegate, interstitialsSelector(), playerViewController);
}

static RetainPtr<UIAction> callToActionPresentedForInterstitial(AVPlayerViewController *playerViewController, NSString *identifier)
{
    RetainPtr<NSObject> configuration = adoptNS([[NSClassFromString(@"AVPictureInPictureInterstitialPresentationConfiguration") alloc] init]);
    ((void (*)(id, SEL, id, id, id))objc_msgSend)(playerViewController.delegate, didStartInterstitialSelector(), playerViewController, identifier, configuration.get());
    return (UIAction *)[configuration valueForKey:@"callToAction"];
}

template<typename Condition>
static bool waitForCondition(Condition&& condition)
{
    for (unsigned attempt = 0; attempt < 100 && !condition(); ++attempt)
        TestWebKitAPI::Util::runFor(0.1_s);
    return condition();
}

static bool enterPictureInPicture(TestWKWebView *webView, NSString *script)
{
    _didEnterPiP = false;
    [webView evaluateJavaScript:script completionHandler:nil];
    return waitForCondition([&] {
        return _didEnterPiP;
    });
}

TEST(CallToActionInPictureInPicture, VideoHasCallToAction)
{
    if (!WebCore::supportsPictureInPicture())
        return;

    RetainPtr webView = createWebView();
    RetainPtr<CallToActionInPiPUIDelegate> handler = adoptNS([[CallToActionInPiPUIDelegate alloc] init]);
    [webView setUIDelegate:handler.get()];

    [webView synchronouslyLoadTestPageNamed:@"CallToActionInPictureInPicture"];

    if (!enterPictureInPicture(webView.get(), @"document.getElementById('enter-pip').click()"))
        return;

    RetainPtr playerViewController = findPlayerViewController();
    ASSERT_TRUE(!!playerViewController);
    if (!supportsInterstitials(playerViewController.get()))
        return;

    EXPECT_TRUE(waitForCondition([&] {
        return [pictureInPictureInterstitials(playerViewController.get()) count];
    }));

    RetainPtr interstitials = pictureInPictureInterstitials(playerViewController.get());
    ASSERT_EQ([interstitials count], 1U);

    NSString *identifier = [(NSObject *)[interstitials firstObject] valueForKey:@"identifier"];
    EXPECT_TRUE([identifier length]);
    EXPECT_TRUE(!!callToActionPresentedForInterstitial(playerViewController.get(), identifier));

    EXPECT_FALSE(!!callToActionPresentedForInterstitial(playerViewController.get(), @"not-the-current-interstitial"));
}

TEST(CallToActionInPictureInPicture, VideoHasNoCallToAction)
{
    if (!WebCore::supportsPictureInPicture())
        return;

    RetainPtr webView = createWebView();
    RetainPtr<CallToActionInPiPUIDelegate> handler = adoptNS([[CallToActionInPiPUIDelegate alloc] init]);
    [webView setUIDelegate:handler.get()];

    [webView synchronouslyLoadTestPageNamed:@"video-with-audio"];

    if (!enterPictureInPicture(webView.get(), @"document.getElementsByTagName('video')[0].webkitSetPresentationMode('picture-in-picture')"))
        return;

    RetainPtr playerViewController = findPlayerViewController();
    ASSERT_TRUE(!!playerViewController);
    if (!supportsInterstitials(playerViewController.get()))
        return;

    TestWebKitAPI::Util::runFor(1_s);
    EXPECT_EQ([pictureInPictureInterstitials(playerViewController.get()) count], 0U);
}

TEST(CallToActionInPictureInPicture, ClearingHandlerEndsInterstitial)
{
    if (!WebCore::supportsPictureInPicture())
        return;

    RetainPtr webView = createWebView();
    RetainPtr<CallToActionInPiPUIDelegate> handler = adoptNS([[CallToActionInPiPUIDelegate alloc] init]);
    [webView setUIDelegate:handler.get()];

    [webView synchronouslyLoadTestPageNamed:@"CallToActionInPictureInPicture"];

    if (!enterPictureInPicture(webView.get(), @"document.getElementById('enter-pip').click()"))
        return;

    RetainPtr playerViewController = findPlayerViewController();
    ASSERT_TRUE(!!playerViewController);
    if (!supportsInterstitials(playerViewController.get()))
        return;

    EXPECT_TRUE(waitForCondition([&] {
        return [pictureInPictureInterstitials(playerViewController.get()) count];
    }));
    ASSERT_EQ([pictureInPictureInterstitials(playerViewController.get()) count], 1U);

    [webView evaluateJavaScript:@"navigator.mediaSession.setActionHandler('call-to-action', null)" completionHandler:nil];
    EXPECT_TRUE(waitForCondition([&] {
        return ![pictureInPictureInterstitials(playerViewController.get()) count];
    }));
    EXPECT_EQ([pictureInPictureInterstitials(playerViewController.get()) count], 0U);
}

} // namespace TestWebKitAPI

#endif // PLATFORM(IOS) && ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
