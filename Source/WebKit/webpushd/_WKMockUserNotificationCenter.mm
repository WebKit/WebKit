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
#import "_WKMockUserNotificationCenter.h"

#import <WebCore/NotificationData.h>
#import <wtf/BlockPtr.h>
#import <wtf/RetainPtr.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/darwin/DispatchOSObject.h>

#if HAVE(FULL_FEATURED_USER_NOTIFICATIONS)

@interface _WKMockUserNotificationCenter ()
- (instancetype)initWithBundleIdentifierInternal:(NSString *)bundleIdentifier;
@end

static _WKMockUserNotificationCenter *centersByBundleIdentifier(NSString *bundleIdentifier)
{
    static NeverDestroyed<RetainPtr<NSMutableDictionary>> centers = adoptNS([NSMutableDictionary new]);

    if (!centers->get()[bundleIdentifier])
        centers->get()[bundleIdentifier] = adoptNS([[_WKMockUserNotificationCenter alloc] initWithBundleIdentifierInternal:bundleIdentifier]).get();

    return centers->get()[bundleIdentifier];
}

@implementation _WKMockUserNotificationCenter {
    OSObjectPtr<dispatch_queue_t> m_queue;
    BOOL m_hasPermission;
    RetainPtr<NSString> m_bundleIdentifier;
    RetainPtr<NSMutableArray> m_notifications;
    RetainPtr<NSNumber> m_appBadge;
}

- (instancetype)initWithBundleIdentifierInternal:(NSString *)bundleIdentifier
{
    self = [super init];
    if (!self)
        return nil;

    m_queue = adoptOSObject(dispatch_queue_create(nullptr, serialQueueWithAutoreleasePoolAttrSingleton()));
    m_bundleIdentifier = bundleIdentifier;
    m_notifications = adoptNS([[NSMutableArray alloc] init]);

    return self;
}

- (instancetype)initWithBundleIdentifier:(NSString *)bundleIdentifier
{
    self = centersByBundleIdentifier(bundleIdentifier);
    return [self retain];
}

- (void)addNotificationRequest:(UNNotificationRequest *)request withCompletionHandler:(nullable void(^)(NSError *error))completionHandler
{
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    [m_notifications.get() addObject:[UNNotification notificationWithRequest:request date:[NSDate now]]];
#pragma clang diagnostic pop

    // For testing purposes, we know that requests without a targetContentIdentifier are for badging only
    if (!request.content.targetContentIdentifier)
        m_appBadge = request.content.badge;

    dispatch_async(m_queue.get(), ^{
        completionHandler(nil);
    });
}

- (NSNumber *)getAppBadgeForTesting
{
    return m_appBadge.get();
}

- (void)getDeliveredNotificationsWithCompletionHandler:(void(^)(NSArray<UNNotification *> *notifications))completionHandler
{
    RetainPtr<NSArray> notifications = adoptNS([m_notifications copy]);
    dispatch_async(m_queue.get(), ^{
        completionHandler(notifications.get());
    });
}


- (void)removePendingNotificationRequestsWithIdentifiers:(NSArray<NSString *> *) identifiers
{
    RetainPtr toRemove = adoptNS([NSMutableArray new]);
    // FIXME: Remove the suppression once https://github.com/llvm/llvm-project/pull/230818 is deployed (rdar://189710680).
    for (SUPPRESS_UNRETAINED_LOCAL UNNotification *notification in m_notifications.get()) {
        if ([identifiers containsObject:retainPtr(notification.request.identifier).get()])
            [toRemove addObject:notification];
    }

    [m_notifications removeObjectsInArray:toRemove.get()];
}

- (void)removeDeliveredNotificationsWithIdentifiers:(NSArray<NSString *> *) identifiers
{
    // For now, the mock UNUserNotificationCenter doesn't distinguish between pending and delivered notifications.
    [self removePendingNotificationRequestsWithIdentifiers:identifiers];
}

- (void)getNotificationSettingsWithCompletionHandler:(void(^)(UNNotificationSettings *settings))completionHandler
{
    BOOL hasPermission = m_hasPermission;
    dispatch_async(m_queue.get(), ^{
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        UNMutableNotificationSettings *settings = [UNMutableNotificationSettings emptySettings];
        settings.authorizationStatus = hasPermission ? UNAuthorizationStatusAuthorized : UNAuthorizationStatusNotDetermined;
ALLOW_DEPRECATED_DECLARATIONS_END
        completionHandler(settings);
    });
}

- (void)requestAuthorizationWithOptions:(UNAuthorizationOptions)options completionHandler:(void (^)(BOOL granted, NSError *))completionHandler
{
    m_hasPermission = YES;
    dispatch_async(m_queue.get(), ^{
        completionHandler(YES, nil);
    });
}

- (void)setNotificationCategories:(NSSet<UNNotificationCategory *> *) categories
{
    // No-op. Stubbed out for compatibiltiy with UNUserNotificationCenter.
}

- (UNNotificationSettings *)notificationSettings
{
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    RetainPtr settings = [UNMutableNotificationSettings emptySettings];
    [settings setAuthorizationStatus:m_hasPermission ? UNAuthorizationStatusAuthorized : UNAuthorizationStatusNotDetermined];
ALLOW_DEPRECATED_DECLARATIONS_END
    return settings.autorelease();
}

@end

#if PLATFORM(MAC)

static RetainPtr<NSMutableDictionary<NSString *, _WKMockWebNotificationCenter *>> webNotificationCenters()
{
    static NeverDestroyed<RetainPtr<NSMutableDictionary<NSString *, _WKMockWebNotificationCenter *>>> centers = adoptNS([NSMutableDictionary new]);
    return centers.get();
}

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
static RetainPtr<NSString> descriptionForTesting(NSString *centerIdentifier, NSUserNotification *notification)
{
    RetainPtr<NSDictionary> userInfo = notification.userInfo;
    bool headTruncatesSubtitle = [retainPtr([userInfo objectForKey:@"headTruncateSubtitle"]) isEqual:@YES];
    bool hasNotificationData = !!WebCore::NotificationData::fromDictionary(userInfo.get());
    return adoptNS([[NSString alloc] initWithFormat:@"%@|%@|%@|%@|%s|%s", centerIdentifier, retainPtr(notification.title).get(), retainPtr(notification.subtitle).get(), retainPtr(notification.informativeText).get(), headTruncatesSubtitle ? "headTruncateSubtitle" : "", hasNotificationData ? "notificationData" : ""]);
}
ALLOW_DEPRECATED_DECLARATIONS_END

@implementation _WKMockWebNotificationCenter {
    RetainPtr<NSMutableArray> m_notifications;
}

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
+ (instancetype)_centerForIdentifier:(NSString *)identifier type:(_NSUserNotificationCenterType)centerType
{
    ASSERT_UNUSED(centerType, centerType == _NSUserNotificationCenterTypeWeb);

    RetainPtr centers = webNotificationCenters();
    RetainPtr<_WKMockWebNotificationCenter> center = [centers objectForKey:identifier];
    if (!center) {
        center = adoptNS([[_WKMockWebNotificationCenter alloc] init]);
        center->m_notifications = adoptNS([NSMutableArray new]);
        [centers setObject:center.get() forKey:identifier];
    }
    return center.autorelease();
}
ALLOW_DEPRECATED_DECLARATIONS_END

+ (NSArray<NSString *> *)deliveredNotificationDescriptionsForTesting
{
    RetainPtr centers = webNotificationCenters();
    RetainPtr<NSArray<NSString *>> identifiers = [centers allKeys];
    RetainPtr<NSArray<NSString *>> sortedIdentifiers = [identifiers sortedArrayUsingSelector:@selector(compare:)];
    RetainPtr descriptions = adoptNS([NSMutableArray new]);
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    // FIXME: Remove the suppressions once https://github.com/llvm/llvm-project/pull/230818 is deployed (rdar://189710680).
    for (SUPPRESS_UNRETAINED_LOCAL NSString *identifier in sortedIdentifiers.get()) {
        RetainPtr<_WKMockWebNotificationCenter> center = [centers objectForKey:identifier];
        for (SUPPRESS_UNRETAINED_LOCAL NSUserNotification *notification in center->m_notifications.get())
            [descriptions addObject:descriptionForTesting(identifier, notification).get()];
    }
ALLOW_DEPRECATED_DECLARATIONS_END
    return descriptions.autorelease();
}

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
+ (NSUserNotification *)latestDeliveredNotificationForTesting:(NSString *)centerIdentifier
{
    RetainPtr<_WKMockWebNotificationCenter> center = [webNotificationCenters() objectForKey:centerIdentifier];
    if (!center)
        return nil;
    return retainPtr([center->m_notifications lastObject]).autorelease();
}

- (void)deliverNotification:(NSUserNotification *)notification
{
    [m_notifications addObject:notification];
}

- (void)removeDeliveredNotification:(NSUserNotification *)notification
{
    RetainPtr<NSString> identifier = notification.identifier;
    [m_notifications filterUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(NSUserNotification *deliveredNotification, NSDictionary *) {
        return ![deliveredNotification.identifier isEqualToString:identifier.get()];
    }]];
}
ALLOW_DEPRECATED_DECLARATIONS_END

@end

#endif // PLATFORM(MAC)

#endif // HAVE(FULL_FEATURED_USER_NOTIFICATIONS)
