/*
 * Copyright (C) 2017-2026 Apple Inc. All rights reserved.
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
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/SiteIsolationUtilities.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <wtf/Vector.h>

// Disabling Lockdown Mode requires specific entitlements. We cannot use these
// as a test within ProcessSwap also covers the case of throwing when the
// entitlement is not present. Thus, only run these tests on non-iOS.
#define HAVE_LOCKDOWNMODE_OPT_OUT !PLATFORM(IOS_FAMILY)

namespace TestWebKitAPI {

TEST(EnhancedSecurity, WebProcessLaunchesWithEnhancedSecurity)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    configuration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_NE([webView _webProcessIdentifier], 0);
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

static bool isEnhancedSecurityEnabled(WKWebView *webView)
{
    __block bool gotResponse = false;
    __block bool isEnhancedSecurityEnabledResult = false;
    [webView _isEnhancedSecurityEnabled:^(BOOL isEnhancedSecurityEnabled) {
        isEnhancedSecurityEnabledResult = isEnhancedSecurityEnabled;
        gotResponse = true;
    }];
    TestWebKitAPI::Util::run(&gotResponse);
    EXPECT_NE([webView _webProcessIdentifier], 0);
    return isEnhancedSecurityEnabledResult;
}

static bool isJITEnabled(WKWebView *webView)
{
    __block bool gotResponse = false;
    __block bool isJITEnabledResult = false;
    [webView _isJITEnabled:^(BOOL isJITEnabled) {
        isJITEnabledResult = isJITEnabled;
        gotResponse = true;
    }];
    TestWebKitAPI::Util::run(&gotResponse);
    EXPECT_NE([webView _webProcessIdentifier], 0);
    return isJITEnabledResult;
}

TEST(EnhancedSecurity, EnhancedSecurityEnablesTrue)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];
    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    NSString *processVariant = [webView _webContentProcessVariantForFrame:nil];
    EXPECT_STREQ("security", processVariant.UTF8String);
}

TEST(EnhancedSecurity, EnhancedSecurityEnableFalse)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];
    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    NSString *processVariant = [webView _webContentProcessVariantForFrame:nil];
    EXPECT_STREQ("standard", processVariant.UTF8String);
}

TEST(EnhancedSecurity, EnhancedSecurityDisablesJIT)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityBaselineJITEnabled", false);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];
    EXPECT_EQ(false, isJITEnabled(webView.get()));
}

#if !PLATFORM(WATCHOS)

static void expectWebAssemblyRuns(WKWebView *webView)
{
    NSString *script = @"(() => {"
        "    const bytes = new Uint8Array(["
        "        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x06, 0x01, 0x60, 0x01, 0x7f, 0x01, 0x7f,"
        "        0x03, 0x02, 0x01, 0x00, 0x07, 0x07, 0x01, 0x03, 0x73, 0x75, 0x6d, 0x00, 0x00,"
        "        0x0a, 0x1b, 0x01, 0x19, 0x01, 0x01, 0x7f, 0x03, 0x40, 0x20, 0x01, 0x20, 0x00, 0x6a, 0x21, 0x01,"
        "        0x20, 0x00, 0x41, 0x01, 0x6b, 0x22, 0x00, 0x0d, 0x00, 0x0b, 0x20, 0x01, 0x0b]);"
        "    const instance = new WebAssembly.Instance(new WebAssembly.Module(bytes));"
        "    let result = 0;"
        "    for (let i = 0; i < 1000; ++i)"
        "        result = instance.exports.sum(1000);"
        "    return result;"
        "})()";
    EXPECT_EQ(500500, [[webView objectByEvaluatingJavaScript:script] intValue]);
}

static NSString *enabledJSCTiers(WKWebView *webView)
{
    __block bool done = false;
    __block RetainPtr<NSString> result;
    [webView _enabledJSCTiersForTesting:^(NSArray<NSString *> *tiers) {
        result = [tiers componentsJoinedByString:@" "];
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    return result.autorelease();
}

static RetainPtr<WKProcessPool> createProcessPool(bool jitEnabled = true)
{
    RetainPtr processPoolConfiguration = adoptNS([_WKProcessPoolConfiguration new]);
    [processPoolConfiguration setJITEnabled:jitEnabled];
    return adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
}

static RetainPtr<WKWebView> loadEnhancedSecurityPage(WKProcessPool *processPool, bool baselineJITFlagEnabled)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [webViewConfiguration setProcessPool:processPool];
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityBaselineJITEnabled", baselineJITFlagEnabled);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];
    return webView;
}

TEST(EnhancedSecurity, EnhancedSecurityKeepsJITDisabledWithoutBaselineJITFlag)
{
    RetainPtr webView = loadEnhancedSecurityPage(createProcessPool().get(), false);

    EXPECT_TRUE(isEnhancedSecurityEnabled(webView.get()));
    EXPECT_FALSE(isJITEnabled(webView.get()));
    EXPECT_WK_STREQ(@"IPInt", enabledJSCTiers(webView.get()));
    expectWebAssemblyRuns(webView.get());
}

TEST(EnhancedSecurity, EnhancedSecurityEnablesBaselineJITWithBaselineJITFlag)
{
    RetainPtr webView = loadEnhancedSecurityPage(createProcessPool().get(), true);

    EXPECT_TRUE(isEnhancedSecurityEnabled(webView.get()));
    EXPECT_TRUE(isJITEnabled(webView.get()));
    EXPECT_WK_STREQ(@"Baseline IPInt BBQ", enabledJSCTiers(webView.get()));
    expectWebAssemblyRuns(webView.get());
}

TEST(EnhancedSecurity, EnhancedSecurityKeepsJITDisabledWithBaselineJITFlagAndClientJITDisabled)
{
    RetainPtr webView = loadEnhancedSecurityPage(createProcessPool(false).get(), true);

    EXPECT_TRUE(isEnhancedSecurityEnabled(webView.get()));
    EXPECT_FALSE(isJITEnabled(webView.get()));
    EXPECT_WK_STREQ(@"IPInt", enabledJSCTiers(webView.get()));
    expectWebAssemblyRuns(webView.get());
}

TEST(EnhancedSecurity, EnhancedSecurityBaselineJITFlagAppliesToProcessesLaunchedLaterInPool)
{
    RetainPtr processPool = createProcessPool();
    RetainPtr earlierWebView = loadEnhancedSecurityPage(processPool.get(), false);
    EXPECT_WK_STREQ(@"IPInt", enabledJSCTiers(earlierWebView.get()));

    RetainPtr flaggedWebView = loadEnhancedSecurityPage(processPool.get(), true);
    EXPECT_WK_STREQ(@"Baseline IPInt BBQ", enabledJSCTiers(flaggedWebView.get()));

    RetainPtr laterWebView = loadEnhancedSecurityPage(processPool.get(), false);
    EXPECT_WK_STREQ(@"Baseline IPInt BBQ", enabledJSCTiers(laterWebView.get()));

    EXPECT_NE([earlierWebView _webProcessIdentifier], [flaggedWebView _webProcessIdentifier]);
    EXPECT_NE([flaggedWebView _webProcessIdentifier], [laterWebView _webProcessIdentifier]);
}

TEST(EnhancedSecurity, StandardWebContentKeepsCSSJITWithBaselineJITFlag)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [webViewConfiguration setProcessPool:createProcessPool().get()];
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityBaselineJITEnabled", true);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_FALSE(isEnhancedSecurityEnabled(webView.get()));
    EXPECT_TRUE([enabledJSCTiers(webView.get()) containsString:@"CSS"]);
}

#endif // !PLATFORM(WATCHOS)

TEST(EnhancedSecurity, EnhancedSecurityNavigationStaysEnabledAfterNavigation)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    TestWebKitAPI::Util::run(&finishedNavigation);
    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));

    finishedNavigation = false;
    NSURL *url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url2]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
}

TEST(EnhancedSecurity, PSONToEnhancedSecurity)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    TestWebKitAPI::Util::run(&finishedNavigation);
    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);
    pid_t pid1 = [webView _webProcessIdentifier];
    EXPECT_NE(pid1, 0);

    finishedNavigation = false;

    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        EXPECT_EQ(preferences.securityRestrictionMode, WKSecurityRestrictionModeNone);
        preferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    NSURL *url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url2]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    // The explicit request starts a new browsing context group, also with site isolation.
    EXPECT_TRUE(isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
    EXPECT_NE(pid1, [webView _webProcessIdentifier]);
}

TEST(EnhancedSecurity, PSONToEnhancedSecuritySamePage)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    TestWebKitAPI::Util::run(&finishedNavigation);
    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);
    pid_t pid1 = [webView _webProcessIdentifier];
    EXPECT_NE(pid1, 0);

    finishedNavigation = false;

    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        EXPECT_EQ(preferences.securityRestrictionMode, WKSecurityRestrictionModeNone);
        preferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    NSURL *url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url2]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    // The explicit request starts a new browsing context group, also with site isolation.
    EXPECT_TRUE(isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
    EXPECT_NE(pid1, [webView _webProcessIdentifier]);
}

static RetainPtr<_WKProcessPoolConfiguration> psonProcessPoolConfiguration()
{
    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().processSwapsOnNavigation = YES;
    processPoolConfiguration.get().usesWebProcessCache = YES;
    processPoolConfiguration.get().prewarmsProcessesAutomatically = YES;
    processPoolConfiguration.get().processSwapsOnNavigationWithinSameNonHTTPFamilyProtocol = YES;
    return processPoolConfiguration;
}

TEST(EnhancedSecurity, PSONToEnhancedSecuritySharedProcessPool)
{
    auto processPoolConfiguration = psonProcessPoolConfiguration();
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    [webViewConfiguration setProcessPool:processPool.get()];
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    TestWebKitAPI::Util::run(&finishedNavigation);
    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);
    pid_t pid1 = [webView _webProcessIdentifier];
    EXPECT_NE(pid1, 0);

    finishedNavigation = false;
    RetainPtr webView2 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    [webView2 setNavigationDelegate:delegate.get()];

    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        EXPECT_EQ(preferences.securityRestrictionMode, WKSecurityRestrictionModeNone);
        preferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    NSURL *url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView2 loadRequest:[NSURLRequest requestWithURL:url2]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView2.get()));
    EXPECT_STREQ("security", [webView2 _webContentProcessVariantForFrame:nil].UTF8String);
    EXPECT_NE(pid1, [webView2 _webProcessIdentifier]);
}

TEST(EnhancedSecurity, PSONToEnhancedSecuritySharedProcessPoolReverse)
{
    auto processPoolConfiguration = psonProcessPoolConfiguration();
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    [webViewConfiguration setProcessPool:processPool.get()];
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);

    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    TestWebKitAPI::Util::run(&finishedNavigation);
    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
    pid_t pid1 = [webView _webProcessIdentifier];
    EXPECT_NE(pid1, 0);

    finishedNavigation = false;
    RetainPtr webView2 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    [webView2 setNavigationDelegate:delegate.get()];

    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        EXPECT_EQ(preferences.securityRestrictionMode, WKSecurityRestrictionModeMaximizeCompatibility);
        preferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    NSURL *url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView2 loadRequest:[NSURLRequest requestWithURL:url2]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView2.get()));
    EXPECT_STREQ("standard", [webView2 _webContentProcessVariantForFrame:nil].UTF8String);
    EXPECT_NE(pid1, [webView2 _webProcessIdentifier]);
}

TEST(EnhancedSecurity, ProcessVariantMatchesConfiguration)
{
    RetainPtr webViewConfiguration1 = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration1.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    RetainPtr webView1 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration1.get()]);

    RetainPtr webViewConfiguration2 = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration2.get(), @"EnhancedSecurityEnabledByDefault", false);
    webViewConfiguration2.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
    RetainPtr webView2 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration2.get()]);

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];

    [webView1 loadRequest:[NSURLRequest requestWithURL:url]];
    [webView1 _test_waitForDidFinishNavigation];
    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView1.get()));
    EXPECT_STREQ("security", [webView1 _webContentProcessVariantForFrame:nil].UTF8String);

    [webView2 loadRequest:[NSURLRequest requestWithURL:url]];
    [webView2 _test_waitForDidFinishNavigation];
    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView2.get()));
    EXPECT_STREQ("standard", [webView2 _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, ProcessCanLaunch)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    configuration.get().processPool = adoptNS([[WKProcessPool alloc] init]).get();
    configuration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView loadHTMLString:@"<html><body>test</body></html>" baseURL:nil];

    // Wait with explicit timeout instead of _test_waitForDidFinishNavigation
    __block bool navigationFinished = false;
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        navigationFinished = true;
    };
    [webView setNavigationDelegate:delegate.get()];

    // Wait up to 10 seconds for navigation to complete
    NSDate *timeout = [NSDate dateWithTimeIntervalSinceNow:10.0];
    while (!navigationFinished && [timeout timeIntervalSinceNow] > 0)
        [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];

    if (navigationFinished)
        NSLog(@"EnhancedSecurity ProcessCanLaunch: Navigation finished");
    else
        NSLog(@"EnhancedSecurity ProcessCanLaunch: Navigation TIMED OUT after 10 seconds");

    auto processID = [webView _webProcessIdentifier];
    NSLog(@"EnhancedSecurity ProcessCanLaunch: Process ID: %d", processID);
    EXPECT_NE(processID, 0);

}

TEST(EnhancedSecurity, CaptivePortalProcessCanLaunch)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    // Create configuration AFTER setting global mode
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    configuration.get().processPool = adoptNS([[WKProcessPool alloc] init]).get();

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView loadHTMLString:@"<html><body>test</body></html>" baseURL:nil];

    // Wait with explicit timeout instead of _test_waitForDidFinishNavigation
    __block bool navigationFinished = false;
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        navigationFinished = true;
    };
    [webView setNavigationDelegate:delegate.get()];

    // Wait up to 10 seconds for navigation to complete
    NSDate *timeout = [NSDate dateWithTimeIntervalSinceNow:10.0];
    while (!navigationFinished && [timeout timeIntervalSinceNow] > 0)
        [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];

    if (navigationFinished)
        NSLog(@"CaptivePortal ProcessCanLaunch: Navigation finished");
    else
        NSLog(@"CaptivePortal ProcessCanLaunch: Navigation TIMED OUT after 10 seconds");

    auto processID = [webView _webProcessIdentifier];
    EXPECT_NE(processID, 0);

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurity, EnhancedSecurityNavigationStaysEnabledAfterSubFrameNavigationRequestDisables)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://example.com/webkit'></iframe>"_s } },
        { "/example_subframe"_s, { "<script>alert('done')</script>"_s } },
        { "/webkit"_s, { "<html></html>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    [webViewConfiguration.get().processPool _setObject:@"WebProcessPlugInWithInternals" forBundleParameter:TestWebKitAPI::Util::TestPlugInClassNameParameter];
    webViewConfiguration.get().defaultWebpagePreferences._enhancedSecurityEnabled = YES;

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];

    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];

    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));

    finishedNavigation = false;
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        EXPECT_TRUE(preferences._enhancedSecurityEnabled);
        EXPECT_FALSE(action.sourceFrame.isMainFrame);
        preferences._enhancedSecurityEnabled = NO;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView evaluateJavaScript:@"location.href = 'https://example.com/example_subframe'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:[webView firstChildFrame]._handle].UTF8String);

}

TEST(EnhancedSecurity, EnhancedSecurityNavigationStaysEnabledAfterSubFrameNavigationRequestDisablesCrossOrigin)
{

    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://example.com/webkit'></iframe>"_s } },
        { "/example_subframe"_s, { "<script>alert('done')</script>"_s } },
        { "/webkit"_s, { "<html></html>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    [webViewConfiguration.get().processPool _setObject:@"WebProcessPlugInWithInternals" forBundleParameter:TestWebKitAPI::Util::TestPlugInClassNameParameter];
    webViewConfiguration.get().defaultWebpagePreferences._enhancedSecurityEnabled = YES;

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];

    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];

    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));

    finishedNavigation = false;
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        EXPECT_TRUE(preferences._enhancedSecurityEnabled);
        EXPECT_FALSE(action.sourceFrame.isMainFrame);
        preferences._enhancedSecurityEnabled = NO;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/example_subframe'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
    // Security restrictions are page-wide, so the cross-site subframe inherits the main frame's
    // process variant even under Site Isolation, where it gets a process of its own.
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:[webView firstChildFrame]._handle].UTF8String);

}

TEST(EnhancedSecurity, EnhancedSecurityNavigationStaysDisabledAfterSubFrameNavigationRequestEnabled)
{

    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://example.com/webkit'></iframe>"_s } },
        { "/example_subframe"_s, { "<script>alert('done')</script>"_s } },
        { "/webkit"_s, { "<html></html>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    [webViewConfiguration.get().processPool _setObject:@"WebProcessPlugInWithInternals" forBundleParameter:TestWebKitAPI::Util::TestPlugInClassNameParameter];
    webViewConfiguration.get().defaultWebpagePreferences._enhancedSecurityEnabled = NO;

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];

    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];

    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));

    finishedNavigation = false;
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        EXPECT_FALSE(preferences._enhancedSecurityEnabled);
        EXPECT_FALSE(action.sourceFrame.isMainFrame);
        preferences._enhancedSecurityEnabled = YES;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView evaluateJavaScript:@"location.href = 'https://example.com/example_subframe'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:[webView firstChildFrame]._handle].UTF8String);

}

TEST(EnhancedSecurity, EnhancedSecurityNavigationStaysDisabledAfterSubFrameNavigationRequestEnabledCrossOrigin)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://example.com/webkit'></iframe>"_s } },
        { "/example_subframe"_s, { "<script>alert('done')</script>"_s } },
        { "/webkit"_s, { "<html></html>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    [webViewConfiguration.get().processPool _setObject:@"WebProcessPlugInWithInternals" forBundleParameter:TestWebKitAPI::Util::TestPlugInClassNameParameter];
    webViewConfiguration.get().defaultWebpagePreferences._enhancedSecurityEnabled = NO;

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];

    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];

    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));

    finishedNavigation = false;
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        EXPECT_FALSE(preferences._enhancedSecurityEnabled);
        EXPECT_FALSE(action.sourceFrame.isMainFrame);
        preferences._enhancedSecurityEnabled = YES;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/example_subframe'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);
    // Security restrictions are page-wide, so the cross-site subframe inherits the main frame's
    // process variant even under Site Isolation, where it gets a process of its own.
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:[webView firstChildFrame]._handle].UTF8String);
}

TEST(EnhancedSecurity, WindowOpenWithNoopenerFromEnhancedSecurityPage)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit', '_blank', 'noopener')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    webViewConfiguration.get().defaultWebpagePreferences._enhancedSecurityEnabled = YES;
    webViewConfiguration.get().preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr openerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr openerDelegate = adoptNS([TestNavigationDelegate new]);
    [openerDelegate allowAnyTLSCertificate];
    [openerWebView setNavigationDelegate:openerDelegate.get()];

    __block RetainPtr<WKWebView> openedWebView;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        openedWebView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
        RetainPtr openedDelegate = adoptNS([TestNavigationDelegate new]);
        [openedDelegate allowAnyTLSCertificate];
        [openedWebView setNavigationDelegate:openedDelegate.get()];
        return openedWebView.get();
    };
    [openerWebView setUIDelegate:uiDelegate.get()];

    [openerWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [openerDelegate waitForDidFinishNavigation];

    while (!openedWebView)
        TestWebKitAPI::Util::spinRunLoop();

    EXPECT_EQ(true, isEnhancedSecurityEnabled(openedWebView.get()));
    EXPECT_STREQ("security", [openedWebView _webContentProcessVariantForFrame:nil].UTF8String);

    bool hasOpener = [[openedWebView objectByEvaluatingJavaScript:@"!!window.opener"] boolValue];
    EXPECT_FALSE(hasOpener);
}

TEST(EnhancedSecurity, WindowOpenWithOpenerFromEnhancedSecurityPage)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    webViewConfiguration.get().defaultWebpagePreferences._enhancedSecurityEnabled = YES;
    webViewConfiguration.get().preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr openerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr openerDelegate = adoptNS([TestNavigationDelegate new]);
    [openerDelegate allowAnyTLSCertificate];
    [openerWebView setNavigationDelegate:openerDelegate.get()];

    __block RetainPtr<WKWebView> openedWebView;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        openedWebView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
        RetainPtr openedDelegate = adoptNS([TestNavigationDelegate new]);
        [openedDelegate allowAnyTLSCertificate];
        [openedWebView setNavigationDelegate:openedDelegate.get()];
        return openedWebView.get();
    };
    [openerWebView setUIDelegate:uiDelegate.get()];

    [openerWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [openerDelegate waitForDidFinishNavigation];

    while (!openedWebView)
        TestWebKitAPI::Util::spinRunLoop();

    EXPECT_EQ(true, isEnhancedSecurityEnabled(openedWebView.get()));
    EXPECT_STREQ("security", [openedWebView _webContentProcessVariantForFrame:nil].UTF8String);
    EXPECT_EQ([openerWebView _webProcessIdentifier], [openedWebView _webProcessIdentifier]);
}

TEST(EnhancedSecurity, WindowOpenNoopenerFromEnhancedSecurityInheritsEnhancedSecurity)
{
    HTTPServer server({
        { "/target"_s, { "target page"_s } },
        { "/opener"_s, { "<script>function openwithnoopener() {w = window.open('https://google.com/', '_blank', 'noopener')}</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto processPoolConfiguration = psonProcessPoolConfiguration();
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);

    RetainPtr standardConfig = server.httpsProxyConfiguration();
    setFeatureEnabled(standardConfig.get(), @"EnhancedSecurityEnabledByDefault", false);
    [standardConfig.get() setProcessPool:processPool.get()];
    standardConfig.get().defaultWebpagePreferences._enhancedSecurityEnabled = NO;
    standardConfig.get().preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr standardWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:standardConfig.get()]);
    RetainPtr standardDelegate = adoptNS([TestNavigationDelegate new]);
    [standardDelegate allowAnyTLSCertificate];
    [standardWebView setNavigationDelegate:standardDelegate.get()];

    [standardWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/target"]]];
    [standardDelegate waitForDidFinishNavigation];

    EXPECT_EQ(false, isEnhancedSecurityEnabled(standardWebView.get()));
    EXPECT_STREQ("standard", [standardWebView _webContentProcessVariantForFrame:nil].UTF8String);
    pid_t standardPid = [standardWebView _webProcessIdentifier];
    EXPECT_NE(standardPid, 0);

    RetainPtr enhancedConfig = server.httpsProxyConfiguration();
    [enhancedConfig.get() setProcessPool:processPool.get()];
    enhancedConfig.get().defaultWebpagePreferences._enhancedSecurityEnabled = YES;
    enhancedConfig.get().preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr openerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 1, 1) configuration:enhancedConfig.get()]);
    RetainPtr openerDelegate = adoptNS([TestNavigationDelegate new]);
    [openerDelegate allowAnyTLSCertificate];
    [openerWebView setNavigationDelegate:openerDelegate.get()];

    __block RetainPtr<WKWebView> openedWebView;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 1, 1) configuration:configuration]);
        RetainPtr openedDelegate = adoptNS([TestNavigationDelegate new]);
        [openedDelegate allowAnyTLSCertificate];
        [openedWebView setNavigationDelegate:openedDelegate.get()];
        return openedWebView.get();
    };
    [openerWebView setUIDelegate:uiDelegate.get()];

    [openerWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/opener"]]];

    [openerDelegate waitForDidFinishNavigation];
    [openerWebView evaluateJavaScript:@"openwithnoopener();" completionHandler:nil];
    while (!openedWebView)
        TestWebKitAPI::Util::spinRunLoop();

    EXPECT_EQ(true, isEnhancedSecurityEnabled(openedWebView.get()));
    EXPECT_STREQ("security", [openedWebView _webContentProcessVariantForFrame:nil].UTF8String);
    EXPECT_NE(standardPid, [openedWebView _webProcessIdentifier]);

    bool hasOpener = [[openedWebView objectByEvaluatingJavaScript:@"!!window.opener"] boolValue];
    EXPECT_FALSE(hasOpener);
}

TEST(EnhancedSecurity, WindowOpenNoopenerFromStandardWithEnhancedSecurityViaDelegate)
{
    HTTPServer server({
        { "/opener"_s, { "<script>function openwithnoopener() {w = window.open('https://webkit.org/opened', '_blank', 'noopener')}</script>"_s } },
        { "/opened"_s, { "opened page"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto processPoolConfiguration = psonProcessPoolConfiguration();
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);

    RetainPtr standardConfig = server.httpsProxyConfiguration();
    setFeatureEnabled(standardConfig.get(), @"EnhancedSecurityEnabledByDefault", false);
    [standardConfig.get() setProcessPool:processPool.get()];
    standardConfig.get().defaultWebpagePreferences._enhancedSecurityEnabled = NO;
    standardConfig.get().preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr openerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:standardConfig.get()]);
    RetainPtr openerDelegate = adoptNS([TestNavigationDelegate new]);
    [openerDelegate allowAnyTLSCertificate];
    [openerWebView setNavigationDelegate:openerDelegate.get()];

    __block RetainPtr<WKWebView> openedWebView;
    __block RetainPtr<TestNavigationDelegate> openedDelegate;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        configuration.defaultWebpagePreferences._enhancedSecurityEnabled = YES;
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
        openedDelegate = adoptNS([TestNavigationDelegate new]);
        [openedDelegate allowAnyTLSCertificate];
        [openedWebView setNavigationDelegate:openedDelegate.get()];
        return openedWebView.get();
    };
    [openerWebView setUIDelegate:uiDelegate.get()];

    [openerWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/opener"]]];
    [openerDelegate waitForDidFinishNavigation];

    EXPECT_EQ(false, isEnhancedSecurityEnabled(openerWebView.get()));

    [openerWebView evaluateJavaScript:@"openwithnoopener();" completionHandler:nil];
    while (!openedWebView)
        TestWebKitAPI::Util::spinRunLoop();

    [openedDelegate waitForDidFinishNavigation];

    EXPECT_EQ(false, isEnhancedSecurityEnabled(openerWebView.get()));
    EXPECT_EQ(true, isEnhancedSecurityEnabled(openedWebView.get()));

    pid_t openerPID = [openerWebView _webProcessIdentifier];
    pid_t openedPID = [openedWebView _webProcessIdentifier];
    bool isEnhanced = isEnhancedSecurityEnabled(openedWebView.get());

    if (isEnhanced) {
        EXPECT_STREQ("security", [openedWebView _webContentProcessVariantForFrame:nil].UTF8String);
        EXPECT_NE(openerPID, openedPID);
    } else
        EXPECT_STREQ("standard", [openedWebView _webContentProcessVariantForFrame:nil].UTF8String);

    bool hasOpener = [[openedWebView objectByEvaluatingJavaScript:@"!!window.opener"] boolValue];
    EXPECT_FALSE(hasOpener);
}

TEST(EnhancedSecurity, WindowOpenNoopenerFromEnhancedSecurityWithStandardViaDelegate)
{
    HTTPServer server({
        { "/opener"_s, { "<script>function openwithnoopener() {w = window.open('https://webkit.org/opened', '_blank', 'noopener')}</script>"_s } },
        { "/opened"_s, { "opened page"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto processPoolConfiguration = psonProcessPoolConfiguration();
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);

    RetainPtr enhancedConfig = server.httpsProxyConfiguration();
    setFeatureEnabled(enhancedConfig.get(), @"EnhancedSecurityEnabledByDefault", false);
    [enhancedConfig.get() setProcessPool:processPool.get()];
    enhancedConfig.get().defaultWebpagePreferences._enhancedSecurityEnabled = YES;
    enhancedConfig.get().preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr openerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:enhancedConfig.get()]);
    RetainPtr openerDelegate = adoptNS([TestNavigationDelegate new]);
    [openerDelegate allowAnyTLSCertificate];
    [openerWebView setNavigationDelegate:openerDelegate.get()];

    __block RetainPtr<WKWebView> openedWebView;
    __block RetainPtr<TestNavigationDelegate> openedDelegate;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        configuration.defaultWebpagePreferences._enhancedSecurityEnabled = NO;
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
        openedDelegate = adoptNS([TestNavigationDelegate new]);
        [openedDelegate allowAnyTLSCertificate];
        [openedWebView setNavigationDelegate:openedDelegate.get()];
        return openedWebView.get();
    };
    [openerWebView setUIDelegate:uiDelegate.get()];

    [openerWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/opener"]]];
    [openerDelegate waitForDidFinishNavigation];

    EXPECT_EQ(true, isEnhancedSecurityEnabled(openerWebView.get()));

    [openerWebView evaluateJavaScript:@"openwithnoopener();" completionHandler:nil];
    while (!openedWebView)
        TestWebKitAPI::Util::spinRunLoop();

    [openedDelegate waitForDidFinishNavigation];

    EXPECT_EQ(true, isEnhancedSecurityEnabled(openerWebView.get()));
    EXPECT_EQ(false, isEnhancedSecurityEnabled(openedWebView.get()));

    pid_t openerPID = [openerWebView _webProcessIdentifier];
    EXPECT_STREQ("standard", [openedWebView _webContentProcessVariantForFrame:nil].UTF8String);
    EXPECT_NE(openerPID, [openedWebView _webProcessIdentifier]);

    bool hasOpener = [[openedWebView objectByEvaluatingJavaScript:@"!!window.opener"] boolValue];
    EXPECT_FALSE(hasOpener);
}

TEST(EnhancedSecurity, LockdownModeTakesPrecedenceOverEnhancedSecurity)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().defaultWebpagePreferences._enhancedSecurityEnabled = YES;
    webViewConfiguration.get().defaultWebpagePreferences.lockdownModeEnabled = YES;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 1, 1) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, EnhancedSecurityRequestedWhenLockdownModeActive)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().defaultWebpagePreferences.lockdownModeEnabled = YES;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(false, isJITEnabled(webView.get()));

    finishedNavigation = false;

    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences._enhancedSecurityEnabled = YES;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    NSURL *url2 = [NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url2]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(true, webViewConfiguration.get().defaultWebpagePreferences.isLockdownModeEnabled);
    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

#if HAVE(LOCKDOWNMODE_OPT_OUT)

TEST(EnhancedSecurity, SystemLockdownModeEnablesEnhancedSecurityWhenLockdownOptsOut)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityBaselineJITEnabled", false);
    webViewConfiguration.get().defaultWebpagePreferences.lockdownModeEnabled = NO;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurity, SystemLockdownModeEnablesEnhancedSecurityWhenBothAPIOptsOut)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityBaselineJITEnabled", false);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
    webViewConfiguration.get().defaultWebpagePreferences.lockdownModeEnabled = NO;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

#endif // HAVE(LOCKDOWNMODE_OPT_OUT)

TEST(EnhancedSecurity, SystemLockdownModeIgnoresWhenSecurityRestrictionModeNoneSet)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurity, SystemLockdownModeIgnoresWhenMaximizeCompatibilitySet)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurity, ForceDisabledOverridesSecurityRestrictionMode)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;

    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"EnhancedSecurityForceDisabled"])
            [webViewConfiguration.get().preferences _setEnabled:YES forFeature:feature];
    }

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    NSString *processVariant = [webView _webContentProcessVariantForFrame:nil];
    EXPECT_STREQ("standard", processVariant.UTF8String);
}

static void enableEnhancedSecurityTestFeature(WKWebViewConfiguration *configuration, NSString *key)
{
    bool found = false;
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:key]) {
            [configuration.preferences _setEnabled:YES forFeature:feature];
            found = true;
            break;
        }
    }
    EXPECT_TRUE(found);
}

static RetainPtr<WKWebView> loadSimplePageForPlatformDefaultTest(WKWebViewConfiguration *configuration)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];
    return webView;
}

TEST(EnhancedSecurity, PlatformDefaultProcessVariant)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityBaselineJITEnabled", false);
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

#if PLATFORM(WATCHOS) || PLATFORM(APPLETV)
    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
#else
    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);
#endif
}

TEST(EnhancedSecurity, PlatformDefaultEnablesEnhancedSecurity)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityBaselineJITEnabled", false);
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault");
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, PlatformDefaultOverridesSecurityRestrictionModeNone)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault");
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, PlatformDefaultOverridesNavigationSecurityRestrictionModeNone)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault");

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, LockdownModeTakesPrecedenceOverPlatformDefault)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault");
    webViewConfiguration.get().defaultWebpagePreferences.lockdownModeEnabled = YES;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, NavigationLockdownModeTakesPrecedenceOverPlatformDefault)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault");

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences.lockdownModeEnabled = YES;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, SystemLockdownModeTakesPrecedenceOverPlatformDefault)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault");
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

static const char* processVariant(WKWebView *webView)
{
    EXPECT_NE([webView _webProcessIdentifier], 0);
    return [webView _webContentProcessVariantForFrame:nil].UTF8String;
}

TEST(EnhancedSecurityPrecedence, TestingHookEnablesSystemLockdownMode)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];
    EXPECT_TRUE([WKProcessPool _lockdownModeEnabledGloballyForTesting]);
    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurityPrecedence, MaximizeCompatibilityReadsBackAsLockdownUnderSystemLockdownMode)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    preferences.get().securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    EXPECT_EQ(WKSecurityRestrictionModeLockdown, preferences.get().securityRestrictionMode);

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurity, ForceDisabledOverridesPlatformDefault)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault");
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityForceDisabled");
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, SystemAppsDefaultEnablesEnhancedSecurity)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setIsSystemApplicationForTesting:YES];
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityBaselineJITEnabled", false);
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, SystemAppsDefaultRequiresPreference)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setIsSystemApplicationForTesting:YES];
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefaultForSystemApps", false);
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, SystemAppsDefaultDoesNotApplyToTestRunner)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefaultForSystemApps");
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, SystemAppsDefaultOverridesSecurityRestrictionModeNone)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setIsSystemApplicationForTesting:YES];
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefaultForSystemApps");
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, SystemAppsDefaultOverridesNavigationSecurityRestrictionModeNone)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setIsSystemApplicationForTesting:YES];
    setFeatureEnabled(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault", false);
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefaultForSystemApps");

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, LockdownModeTakesPrecedenceOverSystemAppsDefault)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setIsSystemApplicationForTesting:YES];
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefaultForSystemApps");
    webViewConfiguration.get().defaultWebpagePreferences.lockdownModeEnabled = YES;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, NavigationLockdownModeTakesPrecedenceOverSystemAppsDefault)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setIsSystemApplicationForTesting:YES];
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefaultForSystemApps");

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences.lockdownModeEnabled = YES;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, SystemLockdownModeTakesPrecedenceOverSystemAppsDefault)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setIsSystemApplicationForTesting:YES];
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefaultForSystemApps");
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_EQ(false, isJITEnabled(webView.get()));
    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurityPrecedence, NoneReadsBackAsLockdownUnderSystemLockdownMode)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    preferences.get().securityRestrictionMode = WKSecurityRestrictionModeNone;
    EXPECT_EQ(WKSecurityRestrictionModeLockdown, preferences.get().securityRestrictionMode);

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurity, ForceDisabledOverridesSystemAppsDefault)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setIsSystemApplicationForTesting:YES];
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefaultForSystemApps");
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityForceDisabled");
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, OptOutEntitlementDisablesSystemAppsDefault)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setIsSystemApplicationForTesting:YES];
    [[webViewConfiguration processPool] _setHasEnhancedSecurityDefaultOptOutEntitlementForTesting:YES];
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefaultForSystemApps");
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);

    [[webViewConfiguration processPool] _clearHasEnhancedSecurityDefaultOptOutEntitlementForTesting];
}

TEST(EnhancedSecurity, OptOutEntitlementDisablesPlatformDefault)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setHasEnhancedSecurityDefaultOptOutEntitlementForTesting:YES];
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault");
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);

    [[webViewConfiguration processPool] _clearHasEnhancedSecurityDefaultOptOutEntitlementForTesting];
}

TEST(EnhancedSecurity, OptOutEntitlementDisablesBothDefaults)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setIsSystemApplicationForTesting:YES];
    [[webViewConfiguration processPool] _setHasEnhancedSecurityDefaultOptOutEntitlementForTesting:YES];
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefault");
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefaultForSystemApps");
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(false, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("standard", [webView _webContentProcessVariantForFrame:nil].UTF8String);

    [[webViewConfiguration processPool] _clearHasEnhancedSecurityDefaultOptOutEntitlementForTesting];
}

TEST(EnhancedSecurity, OptOutEntitlementDoesNotOverrideExplicitEnhancedSecurity)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [[webViewConfiguration processPool] _setHasEnhancedSecurityDefaultOptOutEntitlementForTesting:YES];
    enableEnhancedSecurityTestFeature(webViewConfiguration.get(), @"EnhancedSecurityEnabledByDefaultForSystemApps");
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(webViewConfiguration.get());

    EXPECT_EQ(true, isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", [webView _webContentProcessVariantForFrame:nil].UTF8String);

    [[webViewConfiguration processPool] _clearHasEnhancedSecurityDefaultOptOutEntitlementForTesting];
}

TEST(EnhancedSecurityPrecedence, SystemLockdownModeWithNoRequest)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(configuration.get());
    EXPECT_FALSE(isJITEnabled(webView.get()));
    EXPECT_STREQ("lockdown", processVariant(webView.get()));

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

#if HAVE(LOCKDOWNMODE_OPT_OUT)

TEST(EnhancedSecurityPrecedence, SystemLockdownModeWithLockdownOptOutFallsBackToEnhancedSecurity)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(configuration.get(), @"EnhancedSecurityEnabledByDefault", false);
    configuration.get().defaultWebpagePreferences.lockdownModeEnabled = NO;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(configuration.get());
    EXPECT_TRUE(isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", processVariant(webView.get()));

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurityPrecedence, SystemLockdownModeWithLockdownOptOutAndRequestedNone)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(configuration.get(), @"EnhancedSecurityEnabledByDefault", false);
    configuration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
    configuration.get().defaultWebpagePreferences.lockdownModeEnabled = NO;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(configuration.get());
    EXPECT_TRUE(isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("security", processVariant(webView.get()));

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

#endif // HAVE(LOCKDOWNMODE_OPT_OUT)

TEST(EnhancedSecurityPrecedence, SystemLockdownModeBeatsRequestedMaximizeCompatibility)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    configuration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(configuration.get());
    EXPECT_FALSE(isEnhancedSecurityEnabled(webView.get()));
    EXPECT_STREQ("lockdown", processVariant(webView.get()));

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurityPrecedence, SystemLockdownModeBeatsRequestedNone)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    configuration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(configuration.get());
    EXPECT_STREQ("lockdown", processVariant(webView.get()));

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurityPrecedence, SystemLockdownModeWithRequestedLockdown)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    configuration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeLockdown;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(configuration.get());
    EXPECT_STREQ("lockdown", processVariant(webView.get()));

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurityPrecedence, SystemLockdownModeBeatsForcedEnhancedSecurity)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"ForceEnhancedSecurity"])
            [configuration.get().preferences _setEnabled:YES forFeature:feature];
    }

    RetainPtr webView = loadSimplePageForPlatformDefaultTest(configuration.get());
    EXPECT_STREQ("lockdown", processVariant(webView.get()));

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

TEST(EnhancedSecurityPrecedence, RequestedMaximizeCompatibilityWithoutSystemLockdownMode)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(configuration.get(), @"EnhancedSecurityBaselineJITEnabled", false);
    configuration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(configuration.get());
    EXPECT_TRUE(isEnhancedSecurityEnabled(webView.get()));
    EXPECT_FALSE(isJITEnabled(webView.get()));
    EXPECT_STREQ("security", processVariant(webView.get()));
}

TEST(EnhancedSecurityPrecedence, RequestedNoneWithoutSystemLockdownMode)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(configuration.get(), @"EnhancedSecurityEnabledByDefault", false);
    configuration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeNone;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(configuration.get());
    EXPECT_FALSE(isEnhancedSecurityEnabled(webView.get()));
    EXPECT_TRUE(isJITEnabled(webView.get()));
    EXPECT_STREQ("standard", processVariant(webView.get()));
}

TEST(EnhancedSecurityPrecedence, RequestedLockdownWithoutSystemLockdownMode)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    configuration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeLockdown;
    RetainPtr webView = loadSimplePageForPlatformDefaultTest(configuration.get());
    EXPECT_FALSE(isJITEnabled(webView.get()));
    EXPECT_STREQ("lockdown", processVariant(webView.get()));
}

TEST(EnhancedSecurity, ForceLockdownModeUsesLockdownProcess)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"ForceLockdownMode", true);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

TEST(EnhancedSecurity, ForceLockdownModeTakesPrecedenceOverEnhancedSecurity)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().defaultWebpagePreferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    setFeatureEnabled(webViewConfiguration.get(), @"ForceLockdownMode", true);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];

    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

#if HAVE(LOCKDOWNMODE_OPT_OUT)

TEST(EnhancedSecurity, ForceLockdownModeOverridesLockdownModeOptOut)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().defaultWebpagePreferences.lockdownModeEnabled = NO;
    setFeatureEnabled(webViewConfiguration.get(), @"ForceLockdownMode", true);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    [webView _test_waitForDidFinishNavigation];
    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}


TEST(EnhancedSecurity, ForceLockdownModeOverridesNavigationPolicyOptOut)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(webViewConfiguration.get(), @"ForceLockdownMode", true);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences.lockdownModeEnabled = NO;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    NSURL *url = [NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    TestWebKitAPI::Util::run(&finishedNavigation);

    EXPECT_STREQ("lockdown", [webView _webContentProcessVariantForFrame:nil].UTF8String);
}

#endif // HAVE(LOCKDOWNMODE_OPT_OUT)

static RetainPtr<WKWebViewConfiguration> forceLockdownModePSONConfiguration(const HTTPServer& server, WKProcessPool *processPool, bool forceLockdownMode = true)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPool];
    setFeatureEnabled(configuration.get(), @"ForceLockdownMode", forceLockdownMode);
    return configuration;
}

TEST(EnhancedSecurity, ForceLockdownModeCrossSiteNavigationStaysInLockdownProcess)
{
    HTTPServer server({
        { "/example"_s, { "hi"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:psonProcessPoolConfiguration().get()]);
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get());

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("lockdown", processVariant(webView.get()));
    pid_t examplePID = [webView _webProcessIdentifier];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [delegate waitForDidFinishNavigation];

    EXPECT_NE(examplePID, [webView _webProcessIdentifier]);
    EXPECT_STREQ("lockdown", processVariant(webView.get()));
}

TEST(EnhancedSecurity, ForceLockdownModeCrossSiteNavigationOverridesEnhancedSecurityPolicy)
{
    HTTPServer server({
        { "/example"_s, { "hi"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:psonProcessPoolConfiguration().get()]);
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get());

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("lockdown", processVariant(webView.get()));
    pid_t examplePID = [webView _webProcessIdentifier];

    __block bool decidedPolicy = false;
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
        decidedPolicy = true;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [delegate waitForDidFinishNavigation];

    EXPECT_TRUE(decidedPolicy);
    EXPECT_NE(examplePID, [webView _webProcessIdentifier]);
    EXPECT_STREQ("lockdown", processVariant(webView.get()));
}

TEST(EnhancedSecurity, ForceLockdownModeToggledOnLivePageSwapsProcess)
{
    HTTPServer server({
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:psonProcessPoolConfiguration().get()]);
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get(), false);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("standard", processVariant(webView.get()));
    pid_t standardPID = [webView _webProcessIdentifier];

    // The page's preferences are live, so turning the preference on reloads the page into a Lockdown Mode process.
    setFeatureEnabled([webView configuration], @"ForceLockdownMode", true);
    [delegate waitForDidFinishNavigation];

    EXPECT_STREQ("lockdown", processVariant(webView.get()));
    pid_t lockdownPID = [webView _webProcessIdentifier];
    EXPECT_NE(standardPID, lockdownPID);
    EXPECT_WK_STREQ("https://webkit.org/webkit", [webView URL].absoluteString);

    // Turning it off again swaps back to a standard process.
    setFeatureEnabled([webView configuration], @"ForceLockdownMode", false);
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("standard", processVariant(webView.get()));
    EXPECT_NE(lockdownPID, [webView _webProcessIdentifier]);
}

TEST(EnhancedSecurity, ForceLockdownModeToggledOffOnLivePageSwapsProcess)
{
    HTTPServer server({
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:psonProcessPoolConfiguration().get()]);
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get());

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("lockdown", processVariant(webView.get()));
    pid_t lockdownPID = [webView _webProcessIdentifier];

    // The page was created with the preference on, so the first change it sees must be the preference turning off.
    setFeatureEnabled([webView configuration], @"ForceLockdownMode", false);
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("standard", processVariant(webView.get()));
    EXPECT_NE(lockdownPID, [webView _webProcessIdentifier]);
    EXPECT_WK_STREQ("https://webkit.org/webkit", [webView URL].absoluteString);
}

TEST(EnhancedSecurity, ForceLockdownModeWindowOpenUsesLockdownProcess)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:psonProcessPoolConfiguration().get()]);
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get());
    webViewConfiguration.get().preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr openerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr openerDelegate = adoptNS([TestNavigationDelegate new]);
    [openerDelegate allowAnyTLSCertificate];
    [openerWebView setNavigationDelegate:openerDelegate.get()];

    __block RetainPtr<WKWebView> openedWebView;
    __block bool openedDidFinishNavigation = false;
    RetainPtr openedDelegate = adoptNS([TestNavigationDelegate new]);
    [openedDelegate allowAnyTLSCertificate];
    openedDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        openedDidFinishNavigation = true;
    };
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        openedWebView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
        [openedWebView setNavigationDelegate:openedDelegate.get()];
        return openedWebView.get();
    };
    [openerWebView setUIDelegate:uiDelegate.get()];

    [openerWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [openerDelegate waitForDidFinishNavigation];
    TestWebKitAPI::Util::run(&openedDidFinishNavigation);

    EXPECT_WK_STREQ("https://webkit.org/webkit", [openedWebView URL].absoluteString);
    EXPECT_STREQ("lockdown", processVariant(openerWebView.get()));
    EXPECT_STREQ("lockdown", processVariant(openedWebView.get()));

    // With an opener, the cross-site popup shares the opener's process unless site isolation gives it its own.
    if (isSiteIsolationEnabled(openerWebView.get()))
        EXPECT_NE([openerWebView _webProcessIdentifier], [openedWebView _webProcessIdentifier]);
    else
        EXPECT_EQ([openerWebView _webProcessIdentifier], [openedWebView _webProcessIdentifier]);
}

TEST(EnhancedSecurity, ForceLockdownModeWindowOpenNoopenerUsesNewLockdownProcess)
{
    HTTPServer server({
        { "/example"_s, { "<script>function openWithNoopener() { window.open('https://webkit.org/webkit', '_blank', 'noopener') }</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:psonProcessPoolConfiguration().get()]);
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get());
    webViewConfiguration.get().preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr openerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr openerDelegate = adoptNS([TestNavigationDelegate new]);
    [openerDelegate allowAnyTLSCertificate];
    [openerWebView setNavigationDelegate:openerDelegate.get()];

    __block RetainPtr<TestWKWebView> openedWebView;
    __block bool openedDidFinishNavigation = false;
    RetainPtr openedDelegate = adoptNS([TestNavigationDelegate new]);
    [openedDelegate allowAnyTLSCertificate];
    openedDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        openedDidFinishNavigation = true;
    };
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
        [openedWebView setNavigationDelegate:openedDelegate.get()];
        return openedWebView.get();
    };
    [openerWebView setUIDelegate:uiDelegate.get()];

    [openerWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [openerDelegate waitForDidFinishNavigation];
    pid_t openerPID = [openerWebView _webProcessIdentifier];

    [openerWebView evaluateJavaScript:@"openWithNoopener()" completionHandler:nil];
    TestWebKitAPI::Util::run(&openedDidFinishNavigation);

    // noopener puts the popup in a new browsing context group, so it gets a new process, which must also be Lockdown Mode.
    EXPECT_WK_STREQ("https://webkit.org/webkit", [openedWebView URL].absoluteString);
    EXPECT_FALSE([[openedWebView objectByEvaluatingJavaScript:@"!!window.opener"] boolValue]);
    EXPECT_NE(openerPID, [openedWebView _webProcessIdentifier]);
    EXPECT_STREQ("lockdown", processVariant(openedWebView.get()));
    EXPECT_STREQ("lockdown", processVariant(openerWebView.get()));
}

TEST(EnhancedSecurity, ForceLockdownModeToggledOffKeepsNavigationPolicyOptInWithoutReload)
{
    HTTPServer server({
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:psonProcessPoolConfiguration().get()]);
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get());

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    // The navigation itself opts in to Lockdown Mode, so the page wants Lockdown Mode with or without the preference.
    __block unsigned navigationCount = 0;
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        ++navigationCount;
        preferences.lockdownModeEnabled = YES;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("lockdown", processVariant(webView.get()));
    EXPECT_EQ(1u, navigationCount);
    pid_t lockdownPID = [webView _webProcessIdentifier];

    // Turning the preference off must not reload the page: its own navigation policy still asks for Lockdown Mode.
    __block bool startedNavigation = false;
    delegate.get().didStartProvisionalNavigation = ^(WKWebView *, WKNavigation *) {
        startedNavigation = true;
    };
    setFeatureEnabled([webView configuration], @"ForceLockdownMode", false);
    TestWebKitAPI::Util::runFor(&startedNavigation, 1_s);

    EXPECT_FALSE(startedNavigation);
    EXPECT_EQ(1u, navigationCount);
    EXPECT_STREQ("lockdown", processVariant(webView.get()));
    EXPECT_EQ(lockdownPID, [webView _webProcessIdentifier]);
}

#if HAVE(LOCKDOWNMODE_OPT_OUT)

TEST(EnhancedSecurity, ForceLockdownModeToggledOffRespectsNavigationPolicyOptOut)
{
    HTTPServer server({
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:psonProcessPoolConfiguration().get()]);
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get());
    // Without the preference, the configuration alone would put the page in Lockdown Mode...
    webViewConfiguration.get().defaultWebpagePreferences.lockdownModeEnabled = YES;

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    // ...but the navigation opts the page out.
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences.lockdownModeEnabled = NO;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("lockdown", processVariant(webView.get()));
    pid_t lockdownPID = [webView _webProcessIdentifier];

    // Once the preference stops forcing Lockdown Mode, the navigation's opt-out applies again, so the page must be
    // reloaded into a standard process.
    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };
    setFeatureEnabled([webView configuration], @"ForceLockdownMode", false);
    TestWebKitAPI::Util::runFor(&finishedNavigation, 10_s);

    EXPECT_TRUE(finishedNavigation);
    EXPECT_STREQ("standard", processVariant(webView.get()));
    EXPECT_NE(lockdownPID, [webView _webProcessIdentifier]);
    EXPECT_WK_STREQ("https://webkit.org/webkit", [webView URL].absoluteString);
}

#endif // HAVE(LOCKDOWNMODE_OPT_OUT)

TEST(EnhancedSecurity, ForceLockdownModeToggledDuringProvisionalLoadDoesNotCancelNavigation)
{
    // /slow never responds, so a navigation to it stays provisional until the test stops it.
    HTTPServer server({
        { "/webkit"_s, { "hi"_s } },
        { "/slow"_s, { HTTPResponse::Behavior::NeverSendResponse } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:psonProcessPoolConfiguration().get()]);
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get(), false);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("standard", processVariant(webView.get()));

    __block RetainPtr<NSError> provisionalNavigationError;
    __block bool failedProvisionalNavigation = false;
    delegate.get().didFailProvisionalNavigation = ^(WKWebView *, WKNavigation *, NSError *error) {
        provisionalNavigationError = error;
        failedProvisionalNavigation = true;
    };

    auto requestCountBeforeSlowLoad = server.totalRequests();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/slow"]]];
    TestWebKitAPI::Util::waitFor([&] {
        return server.totalRequests() > requestCountBeforeSlowLoad;
    });
    EXPECT_GT(server.totalRequests(), requestCountBeforeSlowLoad);

    // Changing the preference while the navigation to /slow is still provisional must not cancel that navigation
    // (by reloading the committed page instead).
    setFeatureEnabled([webView configuration], @"ForceLockdownMode", true);
    TestWebKitAPI::Util::runFor(&failedProvisionalNavigation, 1_s);
    EXPECT_FALSE(failedProvisionalNavigation) << "Provisional navigation was cancelled: " << [provisionalNavigationError description].UTF8String;
    EXPECT_TRUE([webView isLoading]);

    // Once the provisional navigation ends, the committed page is reloaded into a Lockdown Mode process.
    __block bool finishedNavigation = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedNavigation = true;
    };
    [webView stopLoading];
    TestWebKitAPI::Util::runFor(&finishedNavigation, 10_s);
    EXPECT_TRUE(finishedNavigation);
    EXPECT_WK_STREQ("https://webkit.org/webkit", [webView URL].absoluteString);
    EXPECT_STREQ("lockdown", processVariant(webView.get()));
}

static RetainPtr<WKProcessPool> prewarmingProcessPoolWithoutProcessCache()
{
    RetainPtr processPoolConfiguration = psonProcessPoolConfiguration();
    // Without the process cache, a cross-site navigation can only get a new process or a prewarmed one.
    processPoolConfiguration.get().usesWebProcessCache = NO;
    return adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
}

static RetainPtr<NSSet> waitForPrewarmedProcesses(WKProcessPool *processPool, NSSet *staleProcessIdentifiers = nil)
{
    RetainPtr<NSSet> prewarmedProcessIdentifiers;
    TestWebKitAPI::Util::waitFor([&] {
        prewarmedProcessIdentifiers = [processPool _prewarmedProcessIdentifiersForTesting];
        return [prewarmedProcessIdentifiers count] && ![prewarmedProcessIdentifiers intersectsSet:staleProcessIdentifiers];
    });
    return prewarmedProcessIdentifiers;
}

// Navigates cross-site, which needs a new Lockdown Mode process, and checks that one of the prewarmed processes was used for it.
static void expectCrossSiteNavigationUsesPrewarmedLockdownProcess(TestWKWebView *webView, TestNavigationDelegate *delegate, NSSet *prewarmedProcessIdentifiers)
{
    EXPECT_GT([prewarmedProcessIdentifiers count], 0u);
    pid_t previousPID = [webView _webProcessIdentifier];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [delegate waitForDidFinishNavigation];

    pid_t newPID = [webView _webProcessIdentifier];
    EXPECT_NE(previousPID, newPID);
    EXPECT_STREQ("lockdown", processVariant(webView));
    EXPECT_TRUE([prewarmedProcessIdentifiers containsObject:@(newPID)]) << "Expected a prewarmed process to be used for the Lockdown Mode page.";
}

TEST(EnhancedSecurity, ForceLockdownModeUsesPrewarmedLockdownProcess)
{
    HTTPServer server({
        { "/example"_s, { "hi"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = prewarmingProcessPoolWithoutProcessCache();
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get());

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("lockdown", processVariant(webView.get()));

    expectCrossSiteNavigationUsesPrewarmedLockdownProcess(webView.get(), delegate.get(), waitForPrewarmedProcesses(processPool.get()).get());
}

TEST(EnhancedSecurity, ForceLockdownModeToggledOnLivePageUsesPrewarmedLockdownProcess)
{
    HTTPServer server({
        { "/example"_s, { "hi"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = prewarmingProcessPoolWithoutProcessCache();
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get(), false);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("standard", processVariant(webView.get()));
    RetainPtr standardPrewarmedProcessIdentifiers = waitForPrewarmedProcesses(processPool.get());

    // Turning the preference on reloads the page into a Lockdown Mode process. The standard prewarmed process
    // can no longer be used by this page, so it should be replaced by a Lockdown Mode one.
    setFeatureEnabled([webView configuration], @"ForceLockdownMode", true);
    [delegate waitForDidFinishNavigation];
    EXPECT_STREQ("lockdown", processVariant(webView.get()));

    expectCrossSiteNavigationUsesPrewarmedLockdownProcess(webView.get(), delegate.get(), waitForPrewarmedProcesses(processPool.get(), standardPrewarmedProcessIdentifiers.get()).get());
}

#if HAVE(LOCKDOWNMODE_OPT_OUT)

// This aims to cover the common configuration where Lockdown Mode is on system-wide and the client exempts
// some sites per navigation. Loading an exempted site must not replace the prewarmed Lockdown Mode process
// that navigations to other sites will use.
TEST(EnhancedSecurity, SystemLockdownModeExemptedSiteKeepsPrewarmedLockdownProcess)
{
    [WKProcessPool _setCaptivePortalModeEnabledGloballyForTesting:YES];

    HTTPServer server({
        { "/example"_s, { "hi"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = prewarmingProcessPoolWithoutProcessCache();
    RetainPtr webViewConfiguration = forceLockdownModePSONConfiguration(server, processPool.get(), false);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];
    delegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if ([action.request.URL.host isEqualToString:@"example.com"])
            preferences.lockdownModeEnabled = NO;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [delegate waitForDidFinishNavigation];
    // With system Lockdown Mode on, an exempted page falls back to Enhanced Security.
    EXPECT_STREQ("security", processVariant(webView.get()));

    // Give any prewarming triggered by the exempted page time to happen before checking which process is prewarmed.
    TestWebKitAPI::Util::runFor(0.5_s);
    expectCrossSiteNavigationUsesPrewarmedLockdownProcess(webView.get(), delegate.get(), waitForPrewarmedProcesses(processPool.get()).get());

    [WKProcessPool _clearCaptivePortalModeEnabledGloballyForTesting];
}

#endif // HAVE(LOCKDOWNMODE_OPT_OUT)

} // namespace TestWebKitAPI
