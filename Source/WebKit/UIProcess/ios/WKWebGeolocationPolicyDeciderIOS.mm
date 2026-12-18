/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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
#import "WKWebGeolocationPolicyDecider.h"

#if PLATFORM(IOS_FAMILY)

#import "UIKitSPI.h"
#import "UIKitUtilities.h"
#import "WKWebViewInternal.h"
#import "WKWebViewPrivateForTesting.h"
#import "WebPageProxy.h"
#import "WebPreferences.h"
#import <CoreLocation/CoreLocation.h>
#import <WebCore/LocalizedStrings.h>
#import <WebCore/SecurityOrigin.h>
#import <wtf/Deque.h>
#import <wtf/FileSystem.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/SoftLinking.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/cf/NotificationCenterCF.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/darwin/DispatchOSObject.h>

SOFT_LINK_FRAMEWORK(CoreLocation)

SOFT_LINK_CLASS(CoreLocation, CLLocationManager)

static const NSInteger kGeolocationChallengeThreshold = 2;
static constexpr Seconds kGeolocationChallengeTimeout = 24_h;
static NSString * const kGeolocationChallengeCount = @"ChallengeCount";
static NSString * const kGeolocationChallengeDate = @"ChallengeDate";
static NSString * const kGeolocationChallengeApproximate = @"ChallengeApproximate";
static NSString * const kGeolocationChallengeApproximateImplicit = @"ChallengeApproximateImplicit";
static CFStringRef CLAppResetChangedNotification = CFSTR("com.apple.locationd.appreset");

static void clearGeolocationCache(CFNotificationCenterRef center, void *observer, CFStringRef name, const void *object, CFDictionaryRef userInfo)
{
    [(__bridge WKWebGeolocationPolicyDecider *)observer clearCache];
}

static bool appHasPreciseLocationPermission()
{
    auto locationManager = adoptNS([allocCLLocationManagerInstance() init]);

    CLAuthorizationStatus authStatus = [locationManager authorizationStatus];
    return (authStatus == kCLAuthorizationStatusAuthorizedAlways || authStatus == kCLAuthorizationStatusAuthorizedWhenInUse)
        && [locationManager accuracyAuthorization] == CLAccuracyAuthorizationFullAccuracy;
}

static NSString *appDisplayName()
{
    auto *bundle = [NSBundle mainBundle];
    NSString *displayName = [bundle objectForInfoDictionaryKey:@"CFBundleDisplayName"];
    if (!displayName)
        displayName = [bundle objectForInfoDictionaryKey:(__bridge NSString *)kCFBundleNameKey];
    if (!displayName)
        displayName = [bundle objectForInfoDictionaryKey:(__bridge NSString *)kCFBundleExecutableKey];
    if (!displayName)
        displayName = [bundle bundleIdentifier];
    return displayName;
}

static RetainPtr<NSString> getToken(const WebCore::SecurityOriginData& securityOrigin, NSURL *requestingURL)
{
    if ([requestingURL isFileURL])
        return [requestingURL path];
    return securityOrigin.host().createNSString();
}

struct PermissionRequest {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(PermissionRequest);

    static std::unique_ptr<PermissionRequest> create(const WebCore::SecurityOriginData& origin, NSURL *requestingURL, WebCore::AccuracyMode requestedAccuracy, WKWebView *view, id<WKWebAllowDenyPolicyListener> listener)
    {
        auto request = std::unique_ptr<PermissionRequest>(new PermissionRequest);
        request->token = getToken(origin, requestingURL);
        request->requestingURL = requestingURL;
        request->requestedAccuracy = requestedAccuracy;
        request->view = view;
        request->listener = listener;
        return request;
    }

    RetainPtr<NSString> token;
    RetainPtr<NSString> domain;
    RetainPtr<NSURL> requestingURL;
    WebCore::AccuracyMode requestedAccuracy;
    RetainPtr<WKWebView> view;
    RetainPtr<id<WKWebAllowDenyPolicyListener>> listener;
};

@implementation WKWebGeolocationPolicyDecider {
@private
    OSObjectPtr<dispatch_queue_t> _diskDispatchQueue;
    RetainPtr<NSMutableDictionary> _sites;
    Deque<std::unique_ptr<PermissionRequest>> _challenges;
    std::unique_ptr<PermissionRequest> _activeChallenge;
}

+ (instancetype)sharedPolicyDecider
{
    static NeverDestroyed<RetainPtr<WKWebGeolocationPolicyDecider>> policyDecider;
    if (!policyDecider.get())
        policyDecider.get() = adoptNS([[WKWebGeolocationPolicyDecider alloc] init]);
    return policyDecider.get().get();
}

- (id)init
{
    self = [super init];
    if (!self)
        return nil;

    _diskDispatchQueue = adoptOSObject(dispatch_queue_create("com.apple.WebKit.WKWebGeolocationPolicyDecider", serialQueueWithAutoreleasePoolAttrSingleton()));

    CFNotificationCenterAddObserver(CFNotificationCenterGetDarwinNotifyCenterSingleton(), (__bridge const void *)self, clearGeolocationCache, protect(CLAppResetChangedNotification), NULL, CFNotificationSuspensionBehaviorCoalesce);

    return self;
}

- (void)dealloc
{
    CFNotificationCenterRemoveObserver(CFNotificationCenterGetDarwinNotifyCenterSingleton(), (__bridge const void *)self, protect(CLAppResetChangedNotification), NULL);
    [super dealloc];
}

- (void)decidePolicyForGeolocationRequestFromOrigin:(const WebCore::SecurityOriginData&)securityOrigin requestingURL:(NSURL *)requestingURL requestedAccuracy:(WebCore::AccuracyMode)requestedAccuracy view:(WKWebView *)view listener:(id<WKWebAllowDenyPolicyListener>)listener
{
    auto permissionRequest = PermissionRequest::create(securityOrigin, requestingURL, requestedAccuracy, view, listener);
    _challenges.append(WTF::move(permissionRequest));
    [self _executeNextChallenge];
}

- (void)_executeNextChallenge
{
    if (_challenges.isEmpty())
        return;
    if (_activeChallenge)
        return;

    _activeChallenge = _challenges.takeFirst();
    [self _loadWithCompletionHandler:^{
        if ([_activeChallenge->view _shouldBypassGeolocationPromptForTesting]) {
            [self _allowActiveChallengeWithAccuracy:WebCore::AccuracyMode::Precise recordingAccuracy:WebCore::AccuracyMode::Precise implicit:NO];
            return;
        }
        bool approximateEnabled = [_activeChallenge->view _page]->preferences().geolocationApproximateEnabled();
        bool hasPrecisePermission = appHasPreciseLocationPermission();
        WebCore::AccuracyMode cappedAccuracy = !approximateEnabled ? WebCore::AccuracyMode::Precise : (hasPrecisePermission ? _activeChallenge->requestedAccuracy : WebCore::AccuracyMode::Approximate);

        NSInteger challengeCount = [self _getChallengeCountFromHistoryForToken:_activeChallenge->token.get() requestingURL:_activeChallenge->requestingURL.get()];
        // Ask again rather than turn a remembered approximate answer into precise on a page without the feature.
        bool rememberedApproximate = [self _getChallengeWasApproximateFromHistoryForToken:_activeChallenge->token.get()];
        bool rememberedImplicit = [self _getChallengeApproximateWasImplicitFromHistoryForToken:_activeChallenge->token.get()];
        // Ask again when the remembered approximate answer came from a single Allow and the alert can now offer precise.
        bool canNowOfferPrecise = approximateEnabled && rememberedApproximate && rememberedImplicit && cappedAccuracy == WebCore::AccuracyMode::Precise;
        if (challengeCount >= kGeolocationChallengeThreshold && (approximateEnabled || !rememberedApproximate) && !canNowOfferPrecise) {
            WebCore::AccuracyMode rememberedAccuracy = rememberedApproximate ? WebCore::AccuracyMode::Approximate : WebCore::AccuracyMode::Precise;
            auto answeredAccuracy = (rememberedApproximate || cappedAccuracy == WebCore::AccuracyMode::Approximate) ? WebCore::AccuracyMode::Approximate : WebCore::AccuracyMode::Precise;
            [self _allowActiveChallengeWithAccuracy:answeredAccuracy recordingAccuracy:rememberedAccuracy implicit:rememberedImplicit];
            return;
        }
        if (challengeCount <= -kGeolocationChallengeThreshold) {
            [self _denyActiveChallenge];
            return;
        }

        RetainPtr applicationName = appDisplayName();
        RetainPtr<NSString> message;

    IGNORE_WARNINGS_BEGIN("format-nonliteral")
        RetainPtr title = adoptNS([[NSString alloc] initWithFormat:WEB_UI_STRING("“%@” would like to use your current location.", "Prompt for a webpage to request location access. The parameter is the domain for the webpage.").createNSString().get(), _activeChallenge->token.get()]);
        if (approximateEnabled && cappedAccuracy == WebCore::AccuracyMode::Precise)
            message = WEB_UI_STRING("Choose how precisely this website can use your location.", "Message asking the person to choose between approximate and precise location for a website").createNSString();
        else if (approximateEnabled && hasPrecisePermission)
            message = WEB_UI_STRING("This website asked for your approximate location.", "Message explaining that a website asked only for approximate location").createNSString();
        else if (hasPrecisePermission)
            message = adoptNS([[NSString alloc] initWithFormat:WEB_UI_STRING("This website will use your precise location because “%@” currently has access to your precise location.", "Message informing the user that the website will have precise location data").createNSString().get(), applicationName.get()]);
        else
            message = adoptNS([[NSString alloc] initWithFormat:WEB_UI_STRING("This website will use your approximate location because “%@” currently has access to your approximate location.", "Message informing the user that the website will have approximate location data").createNSString().get(), applicationName.get()]);
    IGNORE_WARNINGS_END

        RetainPtr alert = WebKit::createUIAlertController(title.get(), message.get());
        RetainPtr denyActionTitle = WEB_UI_STRING_KEY("Don’t Allow", "Don’t Allow (website location dialog)", "Action denying a webpage access to the user’s location.").createNSString();
        RetainPtr denyAction = [UIAlertAction actionWithTitle:denyActionTitle.get() style:(approximateEnabled ? UIAlertActionStyleCancel : UIAlertActionStyleDefault) handler:[weakSelf = WeakObjCPtr<WKWebGeolocationPolicyDecider>(self)](UIAlertAction *) mutable {
            if (auto strongSelf = weakSelf.get())
                [strongSelf _denyActiveChallenge];
        }];
        // With the feature on, Don’t Allow goes last so UIKit places it at the bottom of the alert.
        if (!approximateEnabled)
            [alert addAction:denyAction.get()];

        if (approximateEnabled && cappedAccuracy == WebCore::AccuracyMode::Precise) {
            RetainPtr allowApproximateActionTitle = WEB_UI_STRING("Allow Approximate Location", "Action authorizing a webpage to access only the user’s approximate location.").createNSString();
            RetainPtr allowApproximateAction = [UIAlertAction actionWithTitle:allowApproximateActionTitle.get() style:UIAlertActionStyleDefault handler:[weakSelf = WeakObjCPtr<WKWebGeolocationPolicyDecider>(self)](UIAlertAction *) mutable {
                if (auto strongSelf = weakSelf.get())
                    [strongSelf _allowActiveChallengeWithAccuracy:WebCore::AccuracyMode::Approximate recordingAccuracy:WebCore::AccuracyMode::Approximate implicit:NO];
            }];
            // FIXME: placeholder wording pending human interface and localization review (rdar://177673048).
            RetainPtr allowPreciseActionTitle = WEB_UI_STRING("Allow Precise Location", "Action authorizing a webpage to access the user’s precise location.").createNSString();
            RetainPtr allowPreciseAction = [UIAlertAction actionWithTitle:allowPreciseActionTitle.get() style:UIAlertActionStyleDefault handler:[weakSelf = WeakObjCPtr<WKWebGeolocationPolicyDecider>(self)](UIAlertAction *) mutable {
                if (auto strongSelf = weakSelf.get())
                    [strongSelf _allowActiveChallengeWithAccuracy:WebCore::AccuracyMode::Precise recordingAccuracy:WebCore::AccuracyMode::Precise implicit:NO];
            }];
            [alert addAction:allowApproximateAction.get()];
            [alert addAction:allowPreciseAction.get()];
        } else {
            RetainPtr allowActionTitle = WEB_UI_STRING("Allow", "Action authorizing a webpage to access the user’s location.").createNSString();
            RetainPtr allowAction = [UIAlertAction actionWithTitle:allowActionTitle.get() style:UIAlertActionStyleDefault handler:[weakSelf = WeakObjCPtr<WKWebGeolocationPolicyDecider>(self), cappedAccuracy](UIAlertAction *) mutable {
                if (auto strongSelf = weakSelf.get())
                    [strongSelf _allowActiveChallengeWithAccuracy:cappedAccuracy recordingAccuracy:cappedAccuracy implicit:YES];
            }];
            [alert addAction:allowAction.get()];
        }
        if (approximateEnabled)
            [alert addAction:denyAction.get()];

#if PLATFORM(VISION)
        [_activeChallenge->view _page]->dispatchWillPresentModalUI();
#endif
        [[_activeChallenge->view _wk_viewControllerForFullScreenPresentation] presentViewController:alert.get() animated:YES completion:nil];
    }];
}

- (void)_denyActiveChallenge
{
    if (!_activeChallenge)
        return;

    [self _addChallengeCount:-1 approximate:NO implicit:NO forToken:_activeChallenge->token.get() requestingURL:_activeChallenge->requestingURL.get()];
    [_activeChallenge->listener deny];
    _activeChallenge = nullptr;
    [self _executeNextChallenge];
}

- (void)_allowActiveChallengeWithAccuracy:(WebCore::AccuracyMode)answeredAccuracy recordingAccuracy:(WebCore::AccuracyMode)recordedAccuracy implicit:(BOOL)implicit
{
    if (!_activeChallenge)
        return;

    [self _addChallengeCount:1 approximate:recordedAccuracy == WebCore::AccuracyMode::Approximate implicit:implicit forToken:_activeChallenge->token.get() requestingURL:_activeChallenge->requestingURL.get()];
    [_activeChallenge->listener allowWithAccuracy:answeredAccuracy];
    _activeChallenge = nullptr;
    [self _executeNextChallenge];
}

- (void)clearCache
{
    _sites = nil;

    dispatch_async(_diskDispatchQueue.get(), ^{
        FileSystem::deleteFile(StringImpl::create([self _siteFile]).get());
    });
}

- (NSString *)_siteFileInContainerDirectory:(NSString *)containerDirectory creatingIntermediateDirectoriesIfNecessary:(BOOL)createIntermediateDirectories
{
    NSString *webKitDirectory = [containerDirectory stringByAppendingPathComponent:@"Library/WebKit"];
    if (createIntermediateDirectories)
        [[NSFileManager defaultManager] createDirectoryAtPath:webKitDirectory withIntermediateDirectories:YES attributes:nil error:nil];
    return [webKitDirectory stringByAppendingPathComponent:@"GeolocationSitesV2.plist"];
}

- (NSString *)_siteFile
{
    static NeverDestroyed<RetainPtr<NSString>> sSiteFile;
    if (!sSiteFile.get())
        sSiteFile.get() = [self _siteFileInContainerDirectory:protect(NSHomeDirectory()).get() creatingIntermediateDirectoriesIfNecessary:YES];
    return sSiteFile.get().get();
}

static RetainPtr<NSMutableDictionary> createChallengeDictionary(NSData *data)
{
    NSError *error = nil;
    NSPropertyListFormat dbFormat = NSPropertyListBinaryFormat_v1_0;
    return dynamic_objc_cast<NSMutableDictionary>([NSPropertyListSerialization propertyListWithData:data options:NSPropertyListMutableContainersAndLeaves format:&dbFormat error:&error]);
}

- (void)_loadWithCompletionHandler:(void (^)())completionHandler
{
    ASSERT(isMainRunLoop());
    if (_sites) {
        completionHandler();
        return;
    }

    dispatch_async(_diskDispatchQueue.get(), ^{
        RetainPtr<NSMutableDictionary> sites;
        RetainPtr<NSData> data = [NSData dataWithContentsOfFile:[self _siteFile] options:NSDataReadingMappedIfSafe error:NULL];
        if (data)
            sites = createChallengeDictionary(data.get());
        else
            sites = adoptNS([[NSMutableDictionary alloc] init]);

        dispatch_async(mainDispatchQueueSingleton(), ^{
            if (!_sites)
                _sites = sites;
            completionHandler();
        });
    });
}

- (void)_save
{
    if (![_sites count])
        return;

    NSError *error = nil;
    NSData *data = [NSPropertyListSerialization dataWithPropertyList:_sites.get() format:NSPropertyListBinaryFormat_v1_0 options:0 error:&error];
    if (!data)
        return;

    NSString *siteFilePath = [self _siteFile];
    dispatch_async(_diskDispatchQueue.get(), ^{
        [data writeToFile:siteFilePath atomically:YES];
    });
}

- (NSDictionary *)_unexpiredChallengeHistoryForToken:(NSString *)token
{
    NSDictionary *challengeHistory = dynamic_objc_cast<NSDictionary>([_sites objectForKey:token]);
    NSDate *lastChallengeDate = dynamic_objc_cast<NSDate>([challengeHistory objectForKey:kGeolocationChallengeDate]);
    if (!lastChallengeDate)
        return nil;
    NSDate *expirationDate = [lastChallengeDate dateByAddingTimeInterval:kGeolocationChallengeTimeout.seconds()];
    if ([expirationDate compare:[NSDate date]] == NSOrderedAscending)
        return nil;
    return challengeHistory;
}

- (NSInteger)_getChallengeCountFromHistoryForToken:(NSString *)token requestingURL:(NSURL *)requestingURL
{
    if ([[requestingURL scheme] isEqualToString:@"data"])
        return 0;
    return [dynamic_objc_cast<NSNumber>([[self _unexpiredChallengeHistoryForToken:token] objectForKey:kGeolocationChallengeCount]) integerValue];
}

- (BOOL)_getChallengeWasApproximateFromHistoryForToken:(NSString *)token
{
    return [dynamic_objc_cast<NSNumber>([[self _unexpiredChallengeHistoryForToken:token] objectForKey:kGeolocationChallengeApproximate]) boolValue];
}

- (BOOL)_getChallengeApproximateWasImplicitFromHistoryForToken:(NSString *)token
{
    return [dynamic_objc_cast<NSNumber>([[self _unexpiredChallengeHistoryForToken:token] objectForKey:kGeolocationChallengeApproximateImplicit]) boolValue];
}

- (void)_addChallengeCount:(NSInteger)delta approximate:(BOOL)approximate implicit:(BOOL)implicit forToken:(NSString *)token requestingURL:(NSURL *)requestingURL
{
    NSInteger challengeCount = [self _getChallengeCountFromHistoryForToken:token requestingURL:requestingURL];
    BOOL storedApproximate = [self _getChallengeWasApproximateFromHistoryForToken:token];
    BOOL storedImplicit = [self _getChallengeApproximateWasImplicitFromHistoryForToken:token];
    if (delta > 0) {
        // An allow at a different accuracy than the stored one restarts the count, so mixed answers never add up to a remembered allow.
        if (challengeCount > 0 && approximate != storedApproximate)
            challengeCount = 0;
        // One explicit approximate choice keeps the remembered answer explicit until the count restarts.
        storedImplicit = approximate && implicit && (challengeCount <= 0 || storedImplicit);
        storedApproximate = approximate;
    }
    challengeCount += delta;

    NSDictionary *savedChallenge = @{
        kGeolocationChallengeCount : @(challengeCount),
        kGeolocationChallengeDate : [NSDate date],
        kGeolocationChallengeApproximate : @(storedApproximate),
        kGeolocationChallengeApproximateImplicit : @(storedImplicit)
    };
    [_sites setObject:savedChallenge forKey:token];
    [self _save];
}

@end

#endif // PLATFORM(IOS_FAMILY)
