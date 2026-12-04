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

#if HAVE(TEXT_SCALE_FACTOR)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKFeature.h>
#import <wtf/Scope.h>

#if PLATFORM(MAC)
#import <notify.h>
#else
#import <WebCore/FontCacheCoreText.h>
#endif

namespace TestWebKitAPI {

#if PLATFORM(MAC)
static NSString * const contentSizeCategoryKey = @"UIPreferredContentSizeCategoryName";
#endif

// Changes the category that the UI process reads. This does not tell WebKit about the change.
// On Mac, the argument domain keeps the value in this process, so tests that run at the same time do not change it.
static void setContentSizeCategory(NSString *category)
{
#if PLATFORM(MAC)
    RetainPtr defaults = [NSUserDefaults standardUserDefaults];
    RetainPtr argumentDomain = adoptNS([[defaults volatileDomainForName:NSArgumentDomain] mutableCopy]);
    [argumentDomain setObject:category forKey:contentSizeCategoryKey];
    [defaults setVolatileDomain:argumentDomain.get() forName:NSArgumentDomain];
#else
    WebCore::setContentSizeCategory(category);
#endif
}

static void postContentSizeCategoryDidChange()
{
#if PLATFORM(MAC)
    notify_post("ApplePreferredContentSizeCategoryChangedNotification");
#else
    [[NSNotificationCenter defaultCenter] postNotificationName:UIContentSizeCategoryDidChangeNotification object:nil];
#endif
}

static auto restoreContentSizeCategoryOnExit()
{
#if PLATFORM(MAC)
    return makeScopeExit([originalArgumentDomain = RetainPtr { [[NSUserDefaults standardUserDefaults] volatileDomainForName:NSArgumentDomain] }] {
        [[NSUserDefaults standardUserDefaults] setVolatileDomain:originalArgumentDomain.get() forName:NSArgumentDomain];
#else
    return makeScopeExit([] {
        WebCore::setContentSizeCategory(String());
#endif
    });
}

static RetainPtr<WKWebViewConfiguration> textScaleConfiguration(WKProcessPool *processPool)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setProcessPool:processPool];
    [configuration preferences]._contentSizeCategoryTextScaleEnabled = YES;
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"CSSTextScaleMetaEnabled"])
            [[configuration preferences] _setEnabled:YES forFeature:feature];
    }
    return configuration;
}

static NSString *rootFontSize(TestWKWebView *webView)
{
    return [webView stringByEvaluatingJavaScript:@"getComputedStyle(document.documentElement).fontSize"];
}

static NSString * const scaleMetaHTML = @"<meta name='text-scale' content='scale'>";

TEST(TextScaleMeta, FollowsContentSizeCategory)
{
    auto restoreContentSizeCategory = restoreContentSizeCategoryOnExit();
    setContentSizeCategory(@"UICTContentSizeCategoryXXXL");

    RetainPtr processPool = adoptNS([[WKProcessPool alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:textScaleConfiguration(processPool.get()).get()]);
    [webView synchronouslyLoadHTMLString:scaleMetaHTML];
    Util::waitForConditionWithLogging([&] {
        return [rootFontSize(webView.get()) isEqualToString:@"19px"];
    }, 5, @"Expected the root font size to scale to 19px.");

    setContentSizeCategory(@"UICTContentSizeCategoryL");
    postContentSizeCategoryDidChange();
    Util::waitForConditionWithLogging([&] {
        return [rootFontSize(webView.get()) isEqualToString:@"16px"];
    }, 5, @"Expected the root font size to go back to 16px after the content size category changed.");
}

// The UI process computes the factor once and gives the same value to new web processes.
TEST(TextScaleMeta, CachesFactorForNewWebProcesses)
{
    auto restoreContentSizeCategory = restoreContentSizeCategoryOnExit();
    setContentSizeCategory(@"UICTContentSizeCategoryXXXL");

    RetainPtr processPool = adoptNS([[WKProcessPool alloc] init]);
    RetainPtr firstWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:textScaleConfiguration(processPool.get()).get()]);
    [firstWebView synchronouslyLoadHTMLString:scaleMetaHTML];
    Util::waitForConditionWithLogging([&] {
        return [rootFontSize(firstWebView.get()) isEqualToString:@"19px"];
    }, 5, @"Expected the root font size to scale to 19px.");

    // Change the category without the notification. A recomputed factor would be 1.
    setContentSizeCategory(@"UICTContentSizeCategoryL");
    RetainPtr secondWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:textScaleConfiguration(processPool.get()).get()]);
    [secondWebView synchronouslyLoadHTMLString:scaleMetaHTML];
    EXPECT_NE([firstWebView _webProcessIdentifier], [secondWebView _webProcessIdentifier]);
    Util::waitForConditionWithLogging([&] {
        return [rootFontSize(secondWebView.get()) isEqualToString:@"19px"];
    }, 5, @"Expected the new web process to get the cached factor.");
}

} // namespace TestWebKitAPI

#endif // HAVE(TEXT_SCALE_FACTOR)
