/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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

#import "Helpers/DeprecatedGlobalValues.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKFoundation.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKFeature.h>
#import <wtf/ObjCRuntimeExtras.h>
#import <wtf/Scope.h>

@interface WKPreferencesMessageHandler : NSObject <WKScriptMessageHandler>
@end

@implementation WKPreferencesMessageHandler

- (void)userContentController:(WKUserContentController *)userContentController didReceiveScriptMessage:(WKScriptMessage *)message
{
    receivedScriptMessage = true;
    scriptMessages.append(message);
}

@end

static const char* simpleHTML = R"TESTRESOURCE(
<script>
function log(text)
{
    window.webkit.messageHandlers.testHandler.postMessage(text);
}
log("Loaded");
</script>
)TESTRESOURCE";

TEST(WKPreferencesPrivate, DisableRichJavaScriptFeatures)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration.get().preferences _disableRichJavaScriptFeatures];
    RetainPtr handler = adoptNS([[WKPreferencesMessageHandler alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    [webView loadHTMLString:[NSString stringWithUTF8String:simpleHTML] baseURL:[NSURL URLWithString:@"https://webkit.org"]];
    RetainPtr result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Loaded", result.get());

    [webView evaluateJavaScript:@"canvas = document.createElement('canvas'); log(canvas.getContext('webgl') ? 'WebGL Enabled' : 'WebGL Disabled');" completionHandler:nil];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"WebGL Disabled", result.get());

    [webView evaluateJavaScript:@"log(navigator.gpu ? 'WebGPU Enabled' : 'WebGPU Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"WebGPU Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.AudioContext ? 'Web Audio Enabled' : 'Web Audio Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Web Audio Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.RTCPeerConnection ? 'Web RTC Enabled' : 'Web RTC Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Web RTC Disabled", result.get());

    [webView evaluateJavaScript:@"log(navigator.getGamepads ? 'Gamepad Enabled' : 'Gamepad Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Gamepad Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.webkitSpeechRecognition ? 'SpeechRecognition Enabled' : 'SpeechRecognition Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"SpeechRecognition Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.SpeechSynthesis ? 'SpeechSynthesis Enabled' : 'SpeechSynthesis Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"SpeechSynthesis Disabled", result.get());

    [webView evaluateJavaScript:@"log(navigator.geolocation ? 'Geolocation Enabled' : 'Geolocation Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Geolocation Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.ApplePaySession ? 'ApplePay Enabled' : 'ApplePay Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"ApplePay Disabled", result.get());

    [webView evaluateJavaScript:@"log(navigator.setAppBadge ? 'Badging Enabled' : 'Badging Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Badging Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.BarcodeDetector ? 'Shape Detection Enabled' : 'Shape Detection Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Shape Detection Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.screen && screen.orientation ? 'Screen Orientation Enabled' : 'Screen Orientation Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Screen Orientation Disabled", result.get());

    [webView evaluateJavaScript:@"log(navigator.identity && window.DigitalCredential ? 'Digital Credentials Enabled' : 'Digital Credentials Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Digital Credentials Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.Notification ? 'Notifications Enabled' : 'Notifications Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Notifications Disabled", result.get());

    [webView evaluateJavaScript:@"log('serviceWorker' in navigator && 'BackgroundFetch' in window ? 'Background Fetch Enabled' : 'Background Fetch Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Background Fetch Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.BroadcastChannel ? 'BroadcastChannel Enabled' : 'BroadcastChannel Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"BroadcastChannel Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.caches ? 'Cache API Enabled' : 'Cache API Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Cache API Disabled", result.get());

    [webView evaluateJavaScript:@"log(navigator.contacts ? 'Contact Picker Enabled' : 'Contact Picker Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Contact Picker Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.cookieStore ? 'Cookie Store Enabled' : 'Cookie Store Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Cookie Store Disabled", result.get());

    [webView evaluateJavaScript:@"log('serviceWorker' in navigator && window.cookieStore ? 'Cookie Store Manager Enabled' : 'Cookie Store Manager Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Cookie Store Manager Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.DeviceOrientationEvent && DeviceOrientationEvent.requestPermission ? 'Device Orientation Permission Enabled' : 'Device Orientation Permission Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Device Orientation Permission Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.indexedDB ? 'IndexedDB Enabled' : 'IndexedDB Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"IndexedDB Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.ManagedMediaSource ? 'Managed Media Source Enabled' : 'Managed Media Source Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Managed Media Source Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.MediaRecorder ? 'Media Recorder Enabled' : 'Media Recorder Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Media Recorder Disabled", result.get());

    [webView evaluateJavaScript:@"log(navigator.mediaSession && navigator.mediaSession.coordinator ? 'Media Session Coordinator Enabled' : 'Media Session Coordinator Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Media Session Coordinator Disabled", result.get());

    [webView evaluateJavaScript:@"log('serviceWorker' in navigator && window.Notification ? 'Notification Event Enabled' : 'Notification Event Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Notification Event Disabled", result.get());

    [webView evaluateJavaScript:@"log(navigator.permissions ? 'Permissions API Enabled' : 'Permissions API Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Permissions API Disabled", result.get());

    [webView evaluateJavaScript:@"log('serviceWorker' in navigator && window.PushManager ? 'Push API Enabled' : 'Push API Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Push API Disabled", result.get());

    [webView evaluateJavaScript:@"log('serviceWorker' in navigator ? 'Service Worker Navigation Preload Enabled' : 'Service Worker Navigation Preload Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Service Worker Navigation Preload Disabled", result.get());

    [webView evaluateJavaScript:@"log('serviceWorker' in navigator ? 'Service Workers Enabled' : 'Service Workers Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Service Workers Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.SharedWorker ? 'Shared Worker Enabled' : 'Shared Worker Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Shared Worker Disabled", result.get());

    [webView evaluateJavaScript:@"log(navigator.credentials && navigator.credentials.create ? 'Web Authentication Enabled' : 'Web Authentication Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"Web Authentication Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.WebSocket ? 'WebSocket Enabled' : 'WebSocket Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"WebSocket Disabled", result.get());

    [webView evaluateJavaScript:@"log(window.WebTransport ? 'WebTransport Enabled' : 'WebTransport Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"WebTransport Disabled", result.get());

    [webView evaluateJavaScript:@"log(navigator.xr ? 'WebXR Enabled' : 'WebXR Disabled');" completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
    }];
    result = (NSString *)[getNextMessage() body];
    EXPECT_WK_STREQ(@"WebXR Disabled", result.get());
}

static IMP originalObjectForKeyIMP = nil;

static id swizzledObjectForKeyToReturnString(id self, SEL _cmd, NSString *key)
{
    // Intercept the specific preference key and return wrong type.
    // The key format is: identifier + ".WebKit2" + keyName.
    if ([key isEqualToString:@"TestGroupIdentifier.WebKit2InspectorAttachedHeight"])
        return @"10";
    return wtfCallIMP<id>(originalObjectForKeyIMP, self, _cmd, key);
}

TEST(WKPreferences, UInt32TypeMismatchDoesNotCrash)
{
    // Swizzle [NSUserDefaults objectForKey:] to inject the type mismatch.
    Method method = class_getInstanceMethod([NSUserDefaults class], @selector(objectForKey:));
    originalObjectForKeyIMP = method_setImplementation(method, (IMP)swizzledObjectForKeyToReturnString);

    // Create a configuration with a group identifier.
    // This triggers creation of a WebPageGroup with the identifier, which creates
    // WebPreferences with that identifier. platformInitializeStore() then iterates
    // through FOR_EACH_PERSISTENT_WEBKIT_PREFERENCE and calls
    // platformGetUInt32UserValueForKey() for UInt32 preferences.
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration _setGroupIdentifier:@"TestGroupIdentifier"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    EXPECT_NOT_NULL(webView);

    // Restore original implementation.
    method_setImplementation(method, originalObjectForKeyIMP);
}

#if ENABLE(FULLSCREEN_API)

TEST(WKPreferences, NonCanonicalBoolValueDoesNotCrashWebProcess)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);

    // Matches clients calling -performSelector:withObject: with an NSNumber on a BOOL setter.
    wtfObjCMsgSend<void>([configuration preferences], @selector(_setFullScreenEnabled:), static_cast<uint8_t>(0x18));

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    __block bool webProcessTerminated = false;
    __block bool didFinishNavigation = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        webProcessTerminated = true;
    };
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        didFinishNavigation = true;
    };
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadHTMLString:@"<body>test</body>" baseURL:nil];
    TestWebKitAPI::Util::waitFor(^{
        return webProcessTerminated || didFinishNavigation;
    });

    EXPECT_FALSE(webProcessTerminated);
    EXPECT_TRUE(didFinishNavigation);
}

#endif // ENABLE(FULLSCREEN_API)

TEST(WKPreferences, CopyKeepsSiteIsolationEnabled)
{
    bool defaultValue = [adoptNS([[WKPreferences alloc] init]) _siteIsolationEnabled];

    RetainPtr preferences = adoptNS([[WKPreferences alloc] init]);
    [preferences _setSiteIsolationEnabled:!defaultValue];
    RetainPtr<WKPreferences> copy = adoptNS([preferences copy]);
    EXPECT_EQ([copy _siteIsolationEnabled], !defaultValue);

    [preferences _setSiteIsolationEnabled:defaultValue];
    copy = adoptNS([preferences copy]);
    EXPECT_EQ([copy _siteIsolationEnabled], defaultValue);
}

#if ENABLE(WEB_AUTHN) && HAVE(DIGITAL_CREDENTIALS_UI)
TEST(WKPreferences, DigitalCredentialsDisabledForUnsandboxedAppWithoutEntitlements)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 100, 100)]);
    [webView synchronouslyLoadHTMLString:@"<body></body>" baseURL:[NSURL URLWithString:@"https://example.com/"]];
    EXPECT_WK_STREQ(@"undefined", [webView stringByEvaluatingJavaScript:@"typeof DigitalCredential"]);
}
#endif

#if defined(ENGINEERING_BUILD) && ENGINEERING_BUILD

static auto withdrawGlobalPreferenceOverridesOnExit()
{
    return makeScopeExit([] {
        [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ }];
    });
}

static _WKFeature *featureNamed(NSString *key)
{
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:key])
            return feature;
    }
    return nil;
}

static BOOL isForceEnhancedSecurityEnabled(WKPreferences *preferences)
{
    return [preferences _isEnabledForFeature:featureNamed(@"ForceEnhancedSecurity")];
}

TEST(WKPreferencesPrivate, GlobalPreferenceOverridesOfAnOverridablePreference)
{
    auto withdraw = withdrawGlobalPreferenceOverridesOnExit();

    RetainPtr existing = adoptNS([[WKPreferences alloc] init]);
    EXPECT_FALSE(isForceEnhancedSecurityEnabled(existing.get()));

    [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ @"ForceEnhancedSecurity": @"true" }];

    RetainPtr created = adoptNS([[WKPreferences alloc] init]);
    for (WKPreferences *preferences in @[ existing.get(), created.get() ])
        EXPECT_TRUE(isForceEnhancedSecurityEnabled(preferences));

    [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ }];
    EXPECT_FALSE(isForceEnhancedSecurityEnabled(existing.get()));
    EXPECT_FALSE(isForceEnhancedSecurityEnabled(created.get()));
}

TEST(WKPreferencesPrivate, GlobalPreferenceOverridesOutrankTheClient)
{
    auto withdraw = withdrawGlobalPreferenceOverridesOnExit();

    RetainPtr preferences = adoptNS([[WKPreferences alloc] init]);
    _WKFeature *feature = featureNamed(@"ForceEnhancedSecurity");

    // A set to the value the preference already is set to stores nothing, so
    // does not suitably test client outranking behaviour. Force this by flipping
    // the preference on then off to ensure a client value is stored. The same
    // applies below.
    [preferences _setEnabled:YES forFeature:feature];
    [preferences _setEnabled:NO forFeature:feature];
    EXPECT_FALSE(isForceEnhancedSecurityEnabled(preferences.get()));

    [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ @"ForceEnhancedSecurity": @"true" }];
    EXPECT_TRUE(isForceEnhancedSecurityEnabled(preferences.get()));

    // Sets while the override stands are stored, but the override still outranks them.
    [preferences _setEnabled:YES forFeature:feature];
    [preferences _setEnabled:NO forFeature:feature];
    EXPECT_TRUE(isForceEnhancedSecurityEnabled(preferences.get()));

    [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ }];
    EXPECT_FALSE(isForceEnhancedSecurityEnabled(preferences.get()));

    [preferences _setEnabled:YES forFeature:feature];
    // Only "true" is among its securityOverridableValues, so an override to "false" is refused.
    [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ @"ForceEnhancedSecurity": @"false" }];
    EXPECT_TRUE(isForceEnhancedSecurityEnabled(preferences.get()));
    [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ }];
    EXPECT_TRUE(isForceEnhancedSecurityEnabled(preferences.get()));
}

TEST(WKPreferencesPrivate, GlobalPreferenceOverridesRefuseWhatDoesNotParse)
{
    auto withdraw = withdrawGlobalPreferenceOverridesOnExit();

    RetainPtr preferences = adoptNS([[WKPreferences alloc] init]);

    for (NSString *value in @[ @"1", @"YES", @"TRUE", @" true", @"true ", @"" ]) {
        [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ @"ForceEnhancedSecurity": value }];
        EXPECT_FALSE(isForceEnhancedSecurityEnabled(preferences.get())) << value.UTF8String;
    }

    [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ @"NoSuchPreference": @"true", @"ForceEnhancedSecurity": @"true" }];
    EXPECT_TRUE(isForceEnhancedSecurityEnabled(preferences.get()));
}

TEST(WKPreferencesPrivate, GlobalPreferenceOverridesRefusePreferencesThatAreNotSecurityOverridable)
{
    auto withdraw = withdrawGlobalPreferenceOverridesOnExit();

    RetainPtr preferences = adoptNS([[WKPreferences alloc] init]);
    BOOL canOpenWindowsByDefault = [preferences javaScriptCanOpenWindowsAutomatically];

    [WKPreferences _setGlobalPreferenceOverridesForTesting:@{
        @"JavaScriptCanOpenWindowsAutomatically": canOpenWindowsByDefault ? @"false" : @"true",
        @"EditableLinkBehavior": @"1",
        @"MinimumFontSize": @"21.5",
        @"StandardFontFamily": @"Courier",
    }];

    RetainPtr created = adoptNS([[WKPreferences alloc] init]);
    for (WKPreferences *candidate in @[ preferences.get(), created.get() ]) {
        EXPECT_EQ(canOpenWindowsByDefault, [candidate javaScriptCanOpenWindowsAutomatically]);
        EXPECT_EQ(_WKEditableLinkBehaviorNeverLive, [candidate _editableLinkBehavior]);
        EXPECT_EQ(0., [candidate minimumFontSize]);
        EXPECT_WK_STREQ(@"Times", [candidate _standardFontFamily]);
    }

    // A refused override does not stop an overridable one in the same delivery.
    [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ @"MinimumFontSize": @"21", @"ForceEnhancedSecurity": @"true" }];
    EXPECT_EQ(0., [preferences minimumFontSize]);
    EXPECT_TRUE(isForceEnhancedSecurityEnabled(preferences.get()));
}

TEST(WKPreferencesPrivate, GlobalPreferenceOverridesThatAreNotSecurityOverridableDoNotReachThePage)
{
    auto withdraw = withdrawGlobalPreferenceOverridesOnExit();

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    NSString *html = @"<title>static</title><script>document.title = 'ran';</script>";

    // JavaScriptEnabled is not securityOverridable, so the page keeps running scripts.
    [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ @"JavaScriptEnabled": @"false" }];
    [webView synchronouslyLoadHTMLString:html];
    TestWebKitAPI::Util::waitFor([&] {
        return [[webView title] isEqualToString:@"ran"];
    });
    EXPECT_WK_STREQ(@"ran", [webView title]);
}

#if HAVE(SECURITY_OVERRIDES)

static void setSecurityOverridesInNetworkProcess(WKWebsiteDataStore *dataStore, NSDictionary<NSString *, NSString *> *overrides)
{
    bool done = false;
    [dataStore _setSecurityOverridesInNetworkProcessForTesting:overrides completionHandler:[&] {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
}

TEST(WKPreferencesPrivate, SecurityOverridesFromTheNetworkProcessReachWebPreferences)
{
    RetainPtr dataStore = [WKWebsiteDataStore nonPersistentDataStore];
    auto withdraw = makeScopeExit([&] {
        setSecurityOverridesInNetworkProcess(dataStore.get(), nil);
        [WKPreferences _setGlobalPreferenceOverridesForTesting:@{ }];
    });

    // Spin up the Network process.
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setWebsiteDataStore:dataStore.get()];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadHTMLString:@"<body>network process</body>"];

    RetainPtr preferences = adoptNS([[WKPreferences alloc] init]);
    EXPECT_FALSE(isForceEnhancedSecurityEnabled(preferences.get()));

    setSecurityOverridesInNetworkProcess(dataStore.get(), @{ @"ForceEnhancedSecurity": @"true", @"MinimumFontSize": @"21.5", @"NoSuchPreference": @"1" });
    TestWebKitAPI::Util::waitFor([&] {
        return isForceEnhancedSecurityEnabled(preferences.get());
    });

    // Only the securityOverridable preference gets through, and it still does
    // even though an invalid and non-overridable preference was specified.
    EXPECT_TRUE(isForceEnhancedSecurityEnabled(preferences.get()));
    EXPECT_EQ(0., [preferences minimumFontSize]);

    // A later answer replaces the earlier one rather than adding to it.
    setSecurityOverridesInNetworkProcess(dataStore.get(), @{ @"StandardFontFamily": @"Courier" });
    TestWebKitAPI::Util::waitFor([&] {
        return !isForceEnhancedSecurityEnabled(preferences.get());
    });
    EXPECT_FALSE(isForceEnhancedSecurityEnabled(preferences.get()));
    EXPECT_WK_STREQ(@"Times", [preferences _standardFontFamily]);

    setSecurityOverridesInNetworkProcess(dataStore.get(), @{ });
    EXPECT_FALSE(isForceEnhancedSecurityEnabled(preferences.get()));
}

#endif // HAVE(SECURITY_OVERRIDES)

#endif // ENGINEERING_BUILD
