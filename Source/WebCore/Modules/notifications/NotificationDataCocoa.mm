/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#import "NotificationData.h"

#import "NotificationDirection.h"
#import <wtf/Borrow.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>

namespace WebCore {

namespace NotificationDataKeys {

static NSString * const WebNotificationDefaultActionURLKey = @"WebNotificationDefaultActionURLKey";
static NSString * const WebNotificationTitleKey = @"WebNotificationTitleKey";
static NSString * const WebNotificationBodyKey = @"WebNotificationBodyKey";
static NSString * const WebNotificationIconURLKey = @"WebNotificationIconURLKey";
static NSString * const WebNotificationTagKey = @"WebNotificationTagKey";
static NSString * const WebNotificationLanguageKey = @"WebNotificationLanguageKey";
static NSString * const WebNotificationDirectionKey = @"WebNotificationDirectionKey";
static NSString * const WebNotificationOriginKey = @"WebNotificationOriginKey";
static NSString * const WebNotificationServiceWorkerRegistrationURLKey = @"WebNotificationServiceWorkerRegistrationURLKey";
static NSString * const WebNotificationUUIDStringKey = @"WebNotificationUUIDStringKey";
static NSString * const WebNotificationContextUUIDStringKey = @"WebNotificationContextUUIDStringKey";
static NSString * const WebNotificationSessionIDKey = @"WebNotificationSessionIDKey";
static NSString * const WebNotificationCreationTimeKey = @"WebNotificationCreationTimeKey";
static NSString * const WebNotificationDataKey = @"WebNotificationDataKey";
static NSString * const WebNotificationSilentKey = @"WebNotificationSilentKey";

}

static std::optional<bool> nsValueToOptionalBool(id value)
{
    if (![value isKindOfClass:[NSNumber class]])
        return std::nullopt;

    return [(NSNumber *)value boolValue];
}

std::optional<NotificationData> NotificationData::fromDictionary(NSDictionary *dictionary)
{
    using namespace NotificationDataKeys;

    RetainPtr defaultActionURL = dynamic_objc_cast<NSString>(dictionary[WebNotificationDefaultActionURLKey]);
    RetainPtr title = dynamic_objc_cast<NSString>(dictionary[WebNotificationTitleKey]);
    RetainPtr body = dynamic_objc_cast<NSString>(dictionary[WebNotificationBodyKey]);
    RetainPtr iconURL = dynamic_objc_cast<NSString>(dictionary[WebNotificationIconURLKey]);
    RetainPtr tag = dynamic_objc_cast<NSString>(dictionary[WebNotificationTagKey]);
    RetainPtr language = dynamic_objc_cast<NSString>(dictionary[WebNotificationLanguageKey]);
    RetainPtr originString = dynamic_objc_cast<NSString>(dictionary[WebNotificationOriginKey]);
    RetainPtr serviceWorkerRegistrationURL = dynamic_objc_cast<NSString>(dictionary[WebNotificationServiceWorkerRegistrationURLKey]);
    RetainPtr sessionID = dynamic_objc_cast<NSNumber>(dictionary[WebNotificationSessionIDKey]);
    RetainPtr creationTime = dynamic_objc_cast<NSNumber>(dictionary[WebNotificationCreationTimeKey]);
    RetainPtr notificationData = dynamic_objc_cast<NSData>(dictionary[WebNotificationDataKey]);

    RefPtr<StringImpl> uuidString = StringImpl::create(dynamic_objc_cast<NSString>(dictionary[WebNotificationUUIDStringKey]));
    auto uuid = WTF::UUID::parseVersion4(uuidString);
    if (!uuid)
        return std::nullopt;

    std::optional<ScriptExecutionContextIdentifier> contextIdentifier;
    RefPtr<StringImpl> contextUUIDString = StringImpl::create(dynamic_objc_cast<NSString>(dictionary[WebNotificationContextUUIDStringKey]));
    if (!isEmpty(contextUUIDString)) {
        auto contextUUID = WTF::UUID::parseVersion4(contextUUIDString);
        if (!contextUUID)
            return std::nullopt;

        contextIdentifier = ScriptExecutionContextIdentifier { *contextUUID, Process::identifier() };
    }

    NotificationDirection direction;
    RetainPtr directionNumber = dynamic_objc_cast<NSNumber>(dictionary[WebNotificationDirectionKey]);
    switch ((NotificationDirection)(directionNumber.get().unsignedLongValue)) {
    case NotificationDirection::Auto:
    case NotificationDirection::Ltr:
    case NotificationDirection::Rtl:
        direction = (NotificationDirection)directionNumber.get().unsignedLongValue;
        break;
    default:
        return std::nullopt;
    }

    // dictionaryRepresentation() writes a non-persistent notification's null registration URL as an empty string.
    // Keep it null so the notification stays non-persistent.
    RefPtr<StringImpl> serviceWorkerRegistrationURLString = StringImpl::create(serviceWorkerRegistrationURL.get());
    URL registrationURL = isEmpty(serviceWorkerRegistrationURLString) ? URL { } : URL { WTF::move(serviceWorkerRegistrationURLString) };

    NotificationData data { URL { StringImpl::create(defaultActionURL.get()) }, StringImpl::create(title.get()), StringImpl::create(body.get()), StringImpl::create(iconURL.get()), StringImpl::create(tag.get()), StringImpl::create(language.get()), direction, StringImpl::create(originString.get()), WTF::move(registrationURL), *uuid, contextIdentifier, PAL::SessionID { sessionID.get().unsignedLongLongValue }, WallTime::fromSecondsSinceEpoch(Seconds { creationTime.get().doubleValue }), makeVector(notificationData.get()), nsValueToOptionalBool(dictionary[WebNotificationSilentKey]) };
    return WTF::move(data);
}

NSDictionary *NotificationData::dictionaryRepresentation() const
{
    using namespace NotificationDataKeys;

    RetainPtr result = adoptNS(@{
        WebNotificationDefaultActionURLKey : createNSString(navigateURL.string()).get(),
        WebNotificationTitleKey : createNSString(title).get(),
        WebNotificationBodyKey : createNSString(body).get(),
        WebNotificationIconURLKey : createNSString(iconURL).get(),
        WebNotificationTagKey : createNSString(tag).get(),
        WebNotificationLanguageKey : createNSString(language).get(),
        WebNotificationOriginKey : createNSString(originString).get(),
        WebNotificationDirectionKey : @((unsigned long)direction),
        WebNotificationServiceWorkerRegistrationURLKey : createNSString(serviceWorkerRegistrationURL.string()).get(),
        WebNotificationUUIDStringKey : createNSString(notificationID.toString()).get(),
        WebNotificationSessionIDKey : @(sourceSession.toUInt64()),
        WebNotificationCreationTimeKey : @(creationTime.secondsSinceEpoch().value()),
        WebNotificationDataKey: WTF::toNSData(borrow(data)->span()).autorelease(),
    }.mutableCopy);

    if (contextIdentifier)
        result.get()[WebNotificationContextUUIDStringKey] = createNSString(contextIdentifier->toString()).get();

    if (silent != std::nullopt)
        result.get()[WebNotificationSilentKey] = @(*silent);

    return result.autorelease();
}

} // namespace WebKit
