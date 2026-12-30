/*
 * Copyright (C) 2016 Apple Inc. All rights reserved.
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
#import <WebKit/WKFoundation.h>

#if PLATFORM(MAC) || PLATFORM(IOS_FAMILY)

#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKBackForwardListItemPrivate.h>
#import <WebKit/WKPage.h>
#import <WebKit/WKPagePrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebView.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFeature.h>
#import <wtf/RetainPtr.h>

#if PLATFORM(MAC)

static bool didForceRepaint;

using namespace TestWebKitAPI;

@interface WKWebView ()
- (WKPageRef)_pageForTesting;
@end

@interface SnapshotTestWKWebView : TestWKWebView

@end

@implementation SnapshotTestWKWebView

- (instancetype)init
{
    self = [super initWithFrame:NSMakeRect(0, 0, 800, 600)];
    if (self) {
        [self _disableBackForwardSnapshotVolatilityForTesting];
        [self setAllowsBackForwardNavigationGestures:YES];

        [self.window orderBack:nil];
    }
    return self;
}

static void forceRepaintCallback(WKErrorRef error, void*)
{
    EXPECT_NULL(error);
    didForceRepaint = true;
}

- (void)synchronouslyForceRepaint
{
    didForceRepaint = false;
    WKPageForceRepaint([self _pageForTesting], 0, forceRepaintCallback);
    TestWebKitAPI::Util::run(&didForceRepaint);
}

- (void)synchronouslyLoadTestPageAndForceRepaint:(NSString *)testPageName
{
    [self synchronouslyLoadTestPageNamed:testPageName];
    [self synchronouslyForceRepaint];
    [[self window] display];
}

- (void)synchronouslyLoadRequestPageAndForceRepaint:(NSURLRequest *)request
{
    [self synchronouslyLoadRequestIgnoringSSLErrors:request];
    [self synchronouslyForceRepaint];
    [[self window] display];
}

@end

static bool imagesAreEqual(CGImageRef first, CGImageRef second)
{
    RetainPtr<NSData> firstData = adoptNS((NSData *)CGDataProviderCopyData(CGImageGetDataProvider(first)));
    RetainPtr<NSData> secondData = adoptNS((NSData *)CGDataProviderCopyData(CGImageGetDataProvider(second)));

    return [firstData isEqualTo:secondData.get()];
}

TEST(SnapshotStore, SnapshotUponNavigation)
{
    RetainPtr<SnapshotTestWKWebView> webView = adoptNS([[SnapshotTestWKWebView alloc] init]);

    [webView synchronouslyLoadTestPageAndForceRepaint:@"simple"];

    RetainPtr<WKBackForwardListItem> firstItem = [[webView backForwardList] currentItem];

    RetainPtr<CGImageRef> imageBeforeNavigation = adoptCF([firstItem _copySnapshotForTesting]);
    EXPECT_NULL(imageBeforeNavigation.get());

    [webView synchronouslyLoadTestPageAndForceRepaint:@"lots-of-text"];

    // After navigating, the first item should have a valid back-forward snapshot.
    RetainPtr<CGImageRef> imageAfterNavigation = adoptCF([firstItem _copySnapshotForTesting]);
    EXPECT_NOT_NULL(imageAfterNavigation.get());
    EXPECT_EQ(CGImageGetWidth(imageAfterNavigation.get()), (unsigned long)(800 * [webView window].backingScaleFactor));
}

TEST(SnapshotStore, SnapshotClearedWhenItemIsRemoved)
{
    RetainPtr<SnapshotTestWKWebView> webView = adoptNS([[SnapshotTestWKWebView alloc] init]);

    [webView synchronouslyLoadTestPageAndForceRepaint:@"simple"];
    [webView synchronouslyLoadTestPageAndForceRepaint:@"lots-of-text"];

    RetainPtr<WKBackForwardListItem> item = [[webView backForwardList] currentItem];

    [webView synchronouslyLoadTestPageAndForceRepaint:@"simple"];

    EXPECT_NOT_NULL(adoptCF([item _copySnapshotForTesting]).get());

    [webView goBack];
    [webView _test_waitForDidFinishNavigation];
    [webView goBack];
    [webView _test_waitForDidFinishNavigation];

    // The original second item is still in the forward list, and should still have a snapshot.
    EXPECT_NOT_NULL(adoptCF([item _copySnapshotForTesting]).get());

    [webView synchronouslyLoadTestPageAndForceRepaint:@"lots-of-text"];

    // The original second item shouldn't have an image anymore, because it was invalidated
    // by navigating back past it and then doing another load.
    EXPECT_NULL(adoptCF([item _copySnapshotForTesting]).get());
}

static RetainPtr<NSView> makeRedSquareView()
{
    RetainPtr<NSBox> redSquare = adoptNS([[NSBox alloc] initWithFrame:NSMakeRect(0, 0, 200, 200)]);
    [redSquare setBoxType:NSBoxCustom];
    [redSquare setFillColor:[NSColor redColor]];
    return redSquare;
}

TEST(SnapshotStore, ExplicitSnapshotsChangeUponNavigation)
{
    RetainPtr<SnapshotTestWKWebView> webView = adoptNS([[SnapshotTestWKWebView alloc] init]);

    RetainPtr<NSView> redSquare = makeRedSquareView();
    [[webView superview] addSubview:redSquare.get()];

    [webView synchronouslyLoadTestPageAndForceRepaint:@"lots-of-text"];

    RetainPtr<WKBackForwardListItem> firstItem = [[webView backForwardList] currentItem];
    [webView _saveBackForwardSnapshotForItem:firstItem.get()];
    [redSquare removeFromSuperview];

    RetainPtr<CGImageRef> initialSnapshot = adoptCF([firstItem _copySnapshotForTesting]);
    EXPECT_NOT_NULL(initialSnapshot);

    [webView synchronouslyLoadTestPageAndForceRepaint:@"simple"];

    // After navigating, the first item's snapshot should change.
    RetainPtr<CGImageRef> snapshotAfterNavigation = adoptCF([firstItem _copySnapshotForTesting]);
    EXPECT_NOT_NULL(snapshotAfterNavigation.get());
    EXPECT_FALSE(imagesAreEqual(initialSnapshot.get(), snapshotAfterNavigation.get()));
}

TEST(SnapshotStore, SnapshotsForNeverLoadedPagesDoNotChangeUponNavigation)
{
    RetainPtr<SnapshotTestWKWebView> webView = adoptNS([[SnapshotTestWKWebView alloc] init]);

    RetainPtr<NSView> redSquare = makeRedSquareView();
    [[webView superview] addSubview:redSquare.get()];

    [webView synchronouslyLoadTestPageAndForceRepaint:@"simple"];

    WKRetainPtr<WKSessionStateRef> sessionState = adoptWK(static_cast<WKSessionStateRef>(WKPageCopySessionState([webView _pageForTesting], nullptr, nullptr)));
    WKPageRestoreFromSessionStateWithoutNavigation([webView _pageForTesting], sessionState.get());

    RetainPtr<WKBackForwardListItem> firstItem = [[webView backForwardList] currentItem];
    [webView _saveBackForwardSnapshotForItem:firstItem.get()];
    [redSquare removeFromSuperview];

    [webView synchronouslyLoadTestPageAndForceRepaint:@"lots-of-text"];

    RetainPtr<CGImageRef> initialSnapshot = adoptCF([firstItem _copySnapshotForTesting]);
    EXPECT_NOT_NULL(initialSnapshot);

    [webView synchronouslyLoadTestPageAndForceRepaint:@"simple"];

    // After navigating, the first item's snapshot should not change, because it was
    // never loaded into the view.
    RetainPtr<CGImageRef> snapshotAfterNavigation = adoptCF([firstItem _copySnapshotForTesting]);
    EXPECT_NOT_NULL(snapshotAfterNavigation.get());
    EXPECT_TRUE(imagesAreEqual(initialSnapshot.get(), snapshotAfterNavigation.get()));
}

TEST(SnapshotStore, SnapshottingNullBackForwardItemShouldNotCrash)
{
    RetainPtr<SnapshotTestWKWebView> webView = adoptNS([[SnapshotTestWKWebView alloc] init]);
    [webView _saveBackForwardSnapshotForItem:nil];
}

TEST(SnapshotStore, ClearSiteDataHeader)
{
    HTTPServer server({
        { "/index1.html"_s, { "foo"_s } },
        { "/index2.html"_s, { "bar"_s } },
        { "/logout.html"_s, { { { "Content-Type"_s, "text/html"_s }, { "Clear-Site-Data"_s, "\"cache\""_s } }, "Logged out."_s } },
    }, HTTPServer::Protocol::Https);

    RetainPtr webView = adoptNS([[SnapshotTestWKWebView alloc] init]);
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"ClearSiteDataHTTPHeaderEnabled"]) {
            [[[webView configuration] preferences] _setEnabled:YES forFeature:feature];
            break;
        }
    }

    auto *backForwardList = [webView backForwardList];
    [webView synchronouslyLoadRequestPageAndForceRepaint:server.request("/index1.html"_s)];
    [webView synchronouslyLoadRequestPageAndForceRepaint:server.request("/index2.html"_s)];
    EXPECT_TRUE(!!adoptCF([backForwardList.backItem _copySnapshotForTesting]));

    [webView synchronouslyLoadRequestPageAndForceRepaint:server.request("/logout.html"_s)];
    EXPECT_FALSE(!!adoptCF([backForwardList.backItem _copySnapshotForTesting]));
    EXPECT_FALSE(!!adoptCF([[backForwardList itemAtIndex:-2] _copySnapshotForTesting]));
}

TEST(SnapshotStore, ClearSiteDataHeaderCrossOrigin)
{
    HTTPServer server({
        { "/index1.html"_s, { "foo"_s } },
        { "/crossOrigin.html"_s, { "bar"_s } },
        { "/logout.html"_s, { { { "Content-Type"_s, "text/html"_s }, { "Clear-Site-Data"_s, "\"*\""_s } }, "Logged out."_s } },
    }, HTTPServer::Protocol::Https);

    RetainPtr webView = adoptNS([[SnapshotTestWKWebView alloc] init]);
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"ClearSiteDataHTTPHeaderEnabled"]) {
            [[[webView configuration] preferences] _setEnabled:YES forFeature:feature];
            break;
        }
    }

    auto *backForwardList = [webView backForwardList];
    [webView synchronouslyLoadRequestPageAndForceRepaint:server.request("/index1.html"_s)];
    [webView synchronouslyLoadRequestPageAndForceRepaint:server.requestWithLocalhost("/crossOrigin.html"_s)];
    EXPECT_TRUE(!!adoptCF([backForwardList.backItem _copySnapshotForTesting]));

    [webView synchronouslyLoadRequestPageAndForceRepaint:server.request("/logout.html"_s)];
    // Shouldn't clear the crossOrigin.html snapshot since it was cross-origin.
    EXPECT_TRUE(!!adoptCF([backForwardList.backItem _copySnapshotForTesting]));
    // Should have cleared the index1.html snapshot though since it was same-origin.
    EXPECT_FALSE(!!adoptCF([[backForwardList itemAtIndex:-2] _copySnapshotForTesting]));
}

#endif // PLATFORM(MAC)

#if PLATFORM(IOS_FAMILY) && HAVE(CORE_ANIMATION_RENDER_SERVER)

namespace TestWebKitAPI {

// A snapshot's surface may be set asynchronously (YUV422 conversion). Once it is set, its volatility is final.
static void waitForSnapshotSurface(WKBackForwardListItem *item)
{
    Util::waitForConditionWithLogging([item = RetainPtr { item }] -> bool {
        return [item _hasSnapshotSurfaceForTesting];
    }, 5, @"Timed out waiting for the snapshot surface");
}

// _completeBackSwipeForTesting starts the back navigation; wait for both the gesture and the navigation to finish.
static void completeBackSwipe(WKWebView *webView, WKBackForwardListItem *targetItem)
{
    EXPECT_TRUE([webView _completeBackSwipeForTesting]);
    Util::waitForConditionWithLogging([webView = RetainPtr { webView }] -> bool {
        return [webView _didCallEndSwipeGestureForTesting];
    }, 3, @"Timed out waiting for endSwipeGesture");
    Util::waitForConditionWithLogging([webView = RetainPtr { webView }, targetItem = RetainPtr { targetItem }] -> bool {
        return [webView backForwardList].currentItem == targetItem && ![webView isLoading];
    }, 5, @"Timed out waiting for the back navigation to finish");
}

TEST(SnapshotStore, BackForwardSwipeWithVolatileSnapshots)
{
    [WKWebView _setLastCompletedNavigationSwipeTimeForTesting:nil];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 480)]);
    [webView setAllowsBackForwardNavigationGestures:YES];

    [webView synchronouslyLoadTestPageNamed:@"simple"];
    [webView waitForNextPresentationUpdate];

    RetainPtr firstItem = [[webView backForwardList] currentItem];
    [webView synchronouslyLoadTestPageNamed:@"lots-of-text"];
    [webView waitForNextPresentationUpdate];

    // Recording a navigation snapshot on iOS with no recent completed swipe must produce a volatile IOSurface.
    waitForSnapshotSurface(firstItem.get());
    EXPECT_TRUE([firstItem _isSnapshotVolatileForTesting]);

    // While displayed during a back swipe, the snapshot must become non-volatile.
    EXPECT_TRUE([webView _beginBackSwipeForTesting]);
    EXPECT_TRUE([firstItem _hasSnapshotSurfaceForTesting]);
    EXPECT_FALSE([firstItem _isSnapshotVolatileForTesting]);

    // Completing a swipe records the swipe timestamp and keeps snapshots non-volatile for 7 days.
    completeBackSwipe(webView.get(), firstItem.get());
    [webView _resetNavigationGestureStateForTesting];
    EXPECT_TRUE([firstItem _hasSnapshotSurfaceForTesting]);
    EXPECT_FALSE([firstItem _isSnapshotVolatileForTesting]);

    NSNumber *persistedTimestamp = [[NSUserDefaults standardUserDefaults] objectForKey:@"WebKitLastCompletedNavigationSwipeTime"];
    EXPECT_NOT_NULL(persistedTimestamp);

    // Snapshots recorded later within the 7-day window remain non-volatile. Use an item that has never had a
    // snapshot, so the check cannot pass on an older snapshot.
    [webView synchronouslyLoadTestPageNamed:@"simple2"];
    [webView waitForNextPresentationUpdate];
    RetainPtr itemInWindow = [[webView backForwardList] currentItem];
    EXPECT_FALSE([itemInWindow _hasSnapshotSurfaceForTesting]);
    [webView synchronouslyLoadTestPageNamed:@"lots-of-text"];
    [webView waitForNextPresentationUpdate];
    waitForSnapshotSurface(itemInWindow.get());
    EXPECT_FALSE([itemInWindow _isSnapshotVolatileForTesting]);

    // Persisting to NSUserDefaults is debounced for 1 hour.
    double tenMinutesAgo = [[NSDate dateWithTimeIntervalSinceNow:-600] timeIntervalSince1970];
    [WKWebView _setLastCompletedNavigationSwipeTimeForTesting:[NSDate dateWithTimeIntervalSince1970:tenMinutesAgo]];
    EXPECT_TRUE([webView _beginBackSwipeForTesting]);
    completeBackSwipe(webView.get(), itemInWindow.get());
    [webView _resetNavigationGestureStateForTesting];
    EXPECT_DOUBLE_EQ([[NSUserDefaults standardUserDefaults] doubleForKey:@"WebKitLastCompletedNavigationSwipeTime"], tenMinutesAgo);

    // Once the last completed swipe is older than 7 days, snapshots are marked volatile again. The item's previous
    // snapshot is non-volatile, so it becomes volatile only when the new snapshot is recorded.
    [WKWebView _setLastCompletedNavigationSwipeTimeForTesting:[NSDate dateWithTimeIntervalSinceNow:-(8 * 24 * 3600)]];
    EXPECT_FALSE([itemInWindow _isSnapshotVolatileForTesting]);
    [webView synchronouslyLoadTestPageNamed:@"simple"];
    [webView waitForNextPresentationUpdate];
    Util::waitForConditionWithLogging([itemInWindow] -> bool {
        return [itemInWindow _isSnapshotVolatileForTesting];
    }, 5, @"Timed out waiting for snapshot to become volatile after 7-day window elapsed");
    EXPECT_TRUE([itemInWindow _isSnapshotVolatileForTesting]);

    // Resetting the gesture controller mid-swipe must release the display reference and restore volatility.
    // resetState() does not finish the interactive transition, so this is the last swipe on this web view.
    [WKWebView _setLastCompletedNavigationSwipeTimeForTesting:nil];
    EXPECT_TRUE([webView _beginBackSwipeForTesting]);
    EXPECT_FALSE([itemInWindow _isSnapshotVolatileForTesting]);
    [webView _resetNavigationGestureStateForTesting];
    EXPECT_TRUE([itemInWindow _isSnapshotVolatileForTesting]);

    // Ephemeral (Private Browsing) swipes must not persist a timestamp to NSUserDefaults.
    RetainPtr ephemeralConfig = adoptNS([[WKWebViewConfiguration alloc] init]);
    [ephemeralConfig setWebsiteDataStore:[WKWebsiteDataStore nonPersistentDataStore]];
    RetainPtr ephemeralWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 480) configuration:ephemeralConfig.get()]);
    [ephemeralWebView setAllowsBackForwardNavigationGestures:YES];
    [ephemeralWebView synchronouslyLoadTestPageNamed:@"simple"];
    [ephemeralWebView waitForNextPresentationUpdate];
    RetainPtr ephemeralFirstItem = [[ephemeralWebView backForwardList] currentItem];
    [ephemeralWebView synchronouslyLoadTestPageNamed:@"lots-of-text"];
    [ephemeralWebView waitForNextPresentationUpdate];
    EXPECT_TRUE([ephemeralWebView _beginBackSwipeForTesting]);
    completeBackSwipe(ephemeralWebView.get(), ephemeralFirstItem.get());
    EXPECT_NULL([[NSUserDefaults standardUserDefaults] objectForKey:@"WebKitLastCompletedNavigationSwipeTime"]);

    [WKWebView _setLastCompletedNavigationSwipeTimeForTesting:nil];
    ephemeralWebView = nil;
    webView = nil;
}

} // namespace TestWebKitAPI

#endif // PLATFORM(IOS_FAMILY) && HAVE(CORE_ANIMATION_RENDER_SERVER)

#endif // PLATFORM(MAC) || PLATFORM(IOS_FAMILY)
